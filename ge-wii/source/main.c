/* main.c: prepares the Wii, loads the ROM and starts the game. */
#include <fat.h>
#include <gccore.h>
#include <malloc.h>
#include <ogc/lwp_watchdog.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "audio.h"
#include "crash_report.h"
#include "icon.h"
#include "n64_os.h"
#include "storage.h"
#include "test_script.h"
#include "wii_video.h"

#define ROM_PATH "/goldeneye/baserom.u.z64"
#define ROM_SIZE (12 * 1024 * 1024)
#define CHUNK    (256 * 1024)
/* The packed block with the game's initial values, and how large it is unpacked. */
#define DATA_PLACE 0x21990
#define DATA_SIZE  0x3C550
#define UNPACK_WORK 16384 /* the unpacker uses just over 8 KB of it */

void osCreateThread(void *key, int32_t id, void (*entry)(void *), void *argument,
                    void *stack, int32_t priority);
void osStartThread(void *key);
void mainproc(void *argument);
void input_stop_rumble(void);
uint32_t decompressdata(const uint8_t *packed, uint8_t *out, void *work); /* decompress.c */
#ifdef COOP
void coop_test_start(int difficulty, const int *characters, int films); /* coop.c */
#endif
extern int32_t g_StageNum; /* boss.c: the level the game starts in */

volatile uint64_t free_ticks;

/* The buttons on the Wii itself: RESET stops the game, POWER switches the Wii off. */
static volatile enum { STOP_NONE, STOP_EXIT, STOP_POWER_OFF } stop_request;

static void on_reset(u32 irq, void *context)
{
    (void)irq;
    (void)context;
    stop_request = STOP_EXIT;
}

static void on_power(void) { stop_request = STOP_POWER_OFF; }

static void leave(void)
{
    if (stop_request == STOP_POWER_OFF)
        SYS_ResetSystem(SYS_POWEROFF, 0, 0);
    exit(0); /* back to the program that started us */
}

static void stop(const char *message)
{
    video_console();
    printf("\n\n  GoldenEye cannot start.\n\n  %s\n\n  RESET on the Wii takes you back.\n", message);
    SYS_Report("stop: %s\n", message);
    while (!stop_request)
        VIDEO_WaitVSync();
    leave();
    __builtin_unreachable();
}

/* The game has crashed, but this thread still works: save the message and show it. */
static void show_crash(const char *report)
{
    bool saved;

    VIDEO_SetPostRetraceCallback(NULL);
    GX_SetDrawDoneCallback(NULL);
    AUDIO_StopDMA();
    input_stop_rumble();
    video_console();
    printf("\n\n  GoldenEye has crashed.\n\n%s\n", report);
    for (int i = 0; i < RECENT_LINES; i++)
        printf(" %s\n", storage_recent_line(i));
    saved = storage_write_log();
    if (saved)
        printf("\n  This is also on the card, in goldeneye/log.txt.\n");
    else
        printf("\n  Saving it failed (%s); take a photo of this screen.\n", storage_problem());
    printf("  RESET on the Wii takes you back.\n");
    while (!stop_request)
        VIDEO_WaitVSync();
    leave();
}

/* The ROM stays in the Wii's extra memory; after this the card is only needed for saving. */
static const uint8_t *load_rom(const char *program)
{
    uint8_t *rom = (uint8_t *)(((uint32_t)SYS_GetArena2Lo() + 31) & ~31u);
    uint32_t done = 0;
    const char *device = "sd:";
    FILE *file;

    SYS_SetArena2Lo(rom + ROM_SIZE);
    if (!fatInitDefault())
        stop("No SD card or USB drive found.");
    file = fopen("sd:" ROM_PATH, "rb");
    if (!file) {
        device = "usb:";
        file = fopen("usb:" ROM_PATH, "rb");
    }
    if (!file)
        stop("Put your ROM on the card as " ROM_PATH);
    setvbuf(file, NULL, _IONBF, 0);
    while (done < ROM_SIZE) {
        size_t got = fread(rom + done, 1, CHUNK, file);

        if (got == 0)
            stop("The ROM cannot be read completely.");
        done += got;
    }
    fclose(file);
    /* 80371240 is the start of every .z64; NGEE is GoldenEye for the US. */
    if (*(uint32_t *)rom != 0x80371240 || memcmp(rom + 0x3B, "NGEE", 4) != 0)
        stop("This is not the American .z64 version of GoldenEye.");
    storage_init(device);
    icon_init(program, device);
    return rom;
}

/* The pitch table is the last bytes of that block. */
static void load_sound_table(const uint8_t *rom)
{
    uint8_t *data = memalign(32, DATA_SIZE), *work = memalign(32, UNPACK_WORK);

    if (!data || !work || decompressdata(rom + DATA_PLACE, data, work) != DATA_SIZE)
        stop("The sound table in the ROM cannot be read. Is this a modified ROM?");
    audio_set_table(data + DATA_SIZE - AUDIO_TABLE_SIZE);
    free(work);
    free(data);
}

/*
 * Counts how much time the processor has left. This thread only gets a turn when the game
 * has nothing to do; so a small jump of the clock is free time, a large one is not.
 */
static void measure_free_time(void)
{
    uint64_t last = gettime();

    for (;;) {
        uint64_t now = gettime();

        if (now - last < 100)
            free_ticks += now - last;
        last = now;
    }
}

int main(int argc, char **argv)
{
    static char game_thread;
    const uint8_t *rom;

    crash_report_init();
    SYS_SetResetCallback(on_reset);
    SYS_SetPowerCallback(on_power);
    video_init(0, 0, 0);
    rom = load_rom(argc > 0 ? argv[0] : NULL);
    rom_set(rom, ROM_SIZE);
    load_sound_table(rom);
    test_script_load("sd:/goldeneye/test.txt");
    if (test_script_level())
        g_StageNum = test_script_level();
#ifdef COOP
    if (test_script_coop() >= 0)
        coop_test_start(test_script_coop(), test_script_characters(), test_script_films());
#endif
    SYS_Report("ROM loaded, game starts\n");
    osCreateThread(&game_thread, 3, mainproc, NULL, NULL, 10);
    osStartThread(&game_thread);
    if (test_script_measures())
        measure_free_time();
    while (!stop_request && !test_script_stops()) {
        usleep(300 * 1000);
        if (crash_report_text())
            show_crash(crash_report_text());
        storage_update(false);
        icon_update();
    }
    VIDEO_SetPostRetraceCallback(NULL); /* without screen refreshes the game comes to a halt */
    VIDEO_SetBlack(true);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    input_stop_rumble(); /* do not keep rumbling after the game */
    AUDIO_StopDMA();
    storage_update(true);
    SYS_Report("game stopped\n");
    leave();
}
