/*
 * storage.c: everything we keep on the SD card or USB drive.
 *
 * Writing happens in the main thread, which only gets a turn when the game has nothing to
 * do. That way the game does not stutter while saving.
 */
#include <errno.h>
#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "n64_os.h"
#include "storage.h"

#define LOG_SIZE (32 * 1024)
#define RETRIES  5
#ifdef COOP /* the co-op game keeps its own save */
#define SAVE     "coop"
#else
#define SAVE     "save"
#endif

static const char *device = "sd:";
static bool log_to_card;
static char log_buffer[LOG_SIZE];
static volatile uint32_t log_used;
static char recent[RECENT_LINES][RECENT_LENGTH]; /* the latest messages, for the crash screen */
static uint32_t recent_count;
static char problem[64];

/* Remembers what went wrong while writing, for the screen and the log. Always gives false. */
static bool failed(const char *step)
{
    snprintf(problem, sizeof(problem), "%s, error %d", step, errno);
    return false;
}

const char *storage_problem(void) { return problem; }

const char *storage_recent_line(int number)
{
    return recent_count < RECENT_LINES ? recent[number] : recent[(recent_count + number) % RECENT_LINES];
}

static const char *path(const char *name)
{
    static char full[64];

    snprintf(full, sizeof(full), "%s/goldeneye/%s", device, name);
    return full;
}

void storage_init(const char *found_device)
{
    static const char *names[] = {SAVE ".eep", SAVE ".new", "opslag.eep"};
    FILE *file;

    device = found_device;
    /* Put an empty log.txt in the goldeneye folder to get the log on the card. */
    file = fopen(path("log.txt"), "r");
    if (file) {
        char previous[64];

        fclose(file);
        strcpy(previous, path("log-previous.txt")); /* the log of the previous time is kept */
        remove(previous);
        rename(path("log.txt"), previous);
        file = fopen(path("log.txt"), "w");
        log_to_card = file ? fclose(file) == 0 : false;
        if (!log_to_card)
            failed("creating log.txt");
    }
    for (int i = 0; i < (SAVE[0] == 's' ? 3 : 2); i++) { /* .new only exists if the power failed while saving, opslag is the old name */
        file = fopen(path(names[i]), "rb");
        if (!file)
            continue;
        if (fread(eeprom, 1, SAVE_SIZE, file) >= EEPROM_SIZE) { /* half: a co-op save from before one player had their own */
            SYS_Report("save read from %s\n", names[i]);
            fclose(file);
            return;
        }
        fclose(file);
        memset(eeprom, 0, SAVE_SIZE);
    }
    SYS_Report("no save yet\n");
}

/* First a new file, only then remove the old one: if the power fails there is always a good one. */
static bool write_save(void)
{
    uint8_t copy[SAVE_SIZE];
    char from[64], to[64];
    FILE *file;
    bool good;

    memcpy(copy, eeprom, sizeof(copy));
    strcpy(from, path(SAVE ".new"));
    strcpy(to, path(SAVE ".eep"));
    file = fopen(from, "wb");
    if (!file)
        return failed("opening save");
    good = fwrite(copy, 1, sizeof(copy), file) == sizeof(copy) || failed("writing save");
    if (fclose(file) != 0)
        good = failed("closing save");
    if (!good)
        return false;
    remove(to);
    return rename(from, to) == 0 || failed("renaming save");
}

bool storage_write_log(void)
{
    static char copy[LOG_SIZE];
    static bool good; /* still holds if nothing was added since the last time */
    uint32_t level = IRQ_Disable(), size = log_used;
    FILE *file;

    memcpy(copy, log_buffer, size);
    log_used = 0;
    IRQ_Restore(level);
    if (!log_to_card || size == 0)
        return log_to_card && good;
    file = fopen(path("log.txt"), "a");
    if (!file)
        return good = failed("opening log");
    good = fwrite(copy, 1, size, file) == size || failed("writing log");
    if (fclose(file) != 0)
        good = failed("closing log");
    return good;
}

/* Call a few times per second. now: save even if the game was still writing just now. */
void storage_update(bool now)
{
    static uint32_t written, seen;
    static int attempts;
    uint32_t changes = eeprom_changes;

    if (changes != written && (now || changes == seen)) {
        bool saved = write_save();

        if (saved)
            SYS_Report("saved\n");
        else
            SYS_Report("saving failed: %s\n", problem);
        /* If it fails a few times, wait until the game saves something again. */
        if (saved || ++attempts >= RETRIES) {
            written = changes;
            attempts = 0;
        }
    }
    seen = changes;
    storage_write_log();
}

/* All messages pass through here (see --wrap in the Makefile), so that they reach the card too. */
void __real_SYS_Report(const char *format, ...);

void __wrap_SYS_Report(const char *format, ...)
{
    char line[256];
    uint32_t level, length;
    va_list args;

    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    __real_SYS_Report("%s", line);
    length = strlen(line);
    level = IRQ_Disable();
    if (line[0] != ' ' && strncmp(line, "CRASH", 5) != 0)
        snprintf(recent[recent_count++ % RECENT_LINES], RECENT_LENGTH, "%.*s", (int)strcspn(line, "\n"), line);
    if (!log_to_card)
        length = LOG_SIZE + 1; /* do not keep */
    if (log_used + length <= LOG_SIZE) {
        memcpy(log_buffer + log_used, line, length);
        log_used += length;
    }
    IRQ_Restore(level);
}
