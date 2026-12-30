/*
 * nunchuk_link.c: keeps the connection between the Wii Remote and the Nunchuk going.
 *
 * libogc reads 224 bytes from the Nunchuk when it is plugged in. If that fails once, libogc keeps waiting for ever, also
 * for the next Nunchuk, and does not give back the memory. The linker (--wrap in the Makefile) puts the functions here
 * in between: a failed read is cleaned up, and a remote without a Nunchuk is asked every second what is plugged in.
 */
#include <gccore.h>
#include <string.h>
#include <ogc/lwp_heap.h>
#include <wiiuse/wpad.h>

#include "device.h"
#include "test_script.h"

#define EXTENSION_BYTES 224
#define ID_PLACE        220     /* the last four bytes say what kind of extension it is */
#define HANDSHAKE       0x20    /* WIIMOTE_STATE_EXP_HANDSHAKE and _EXP_FAILED in libogc */
#define FAILED          0x40
#define ASK_EVERY       60      /* frames */
#define STUCK_AFTER     3       /* times asked without any progress */

typedef struct wiimote_t Remote;

extern heap_cntrl __wkspace_heap;
void wiiuse_status(Remote *wm, cmd_blk_cb done);
void wiiuse_disable_expansion(Remote *wm);
void wiiuse_send_next_command(Remote *wm);
void wiiuse_handshake_expansion(Remote *wm, ubyte *data, uword len);
void __real_wiiuse_handshake_expansion_start(Remote *wm);
int __real_wiiuse_read_data(Remote *wm, ubyte *buffer, uint address, uword len, cmd_blk_cb done);

static Remote *remotes[REMOTES];
static volatile unsigned started[REMOTES], failed[REMOTES];
static bool handling;

static void clear_state(Remote *wm, int bits) { *(int *)&wm->state &= ~bits; }

/* Replaces the callback of libogc. That one does nothing with a failed read, or takes half an answer for a real one. */
static void extension_read(Remote *wm, ubyte *data, uword len)
{
    uint32_t id = 0;

    if (len == EXTENSION_BYTES && !test_script_nunchuk_fails())
        memcpy(&id, data + ID_PLACE, sizeof(id));
    if (id == 0 || id == 0xFFFFFFFF) {
        __lwp_heap_free(&__wkspace_heap, data);
        clear_state(wm, HANDSHAKE);
        if (wm->unid < REMOTES)
            failed[wm->unid]++;
        return;
    }
    handling = true;
    wiiuse_handshake_expansion(wm, data, len);
    handling = false;
}

void __wrap_wiiuse_handshake_expansion_start(Remote *wm)
{
    if (wm->unid < REMOTES) {
        remotes[wm->unid] = wm;
        if (!(wm->state & HANDSHAKE))
            started[wm->unid]++;
    }
    __real_wiiuse_handshake_expansion_start(wm);
}

int __wrap_wiiuse_read_data(Remote *wm, ubyte *buffer, uint address, uword len, cmd_blk_cb done)
{
    int sent;

    if (wm && wm->unid < REMOTES)
        remotes[wm->unid] = wm;
    if (done != wiiuse_handshake_expansion)
        return __real_wiiuse_read_data(wm, buffer, address, len, done);
    /* Without calibration libogc reads again while it already uses the answer, and then frees the memory twice. */
    if (handling)
        return 0;
    sent = __real_wiiuse_read_data(wm, buffer, address, len, extension_read);
    if (!sent) {
        if (buffer)
            __lwp_heap_free(&__wkspace_heap, buffer);
        clear_state(wm, HANDSHAKE);
        if (wm->unid < REMOTES)
            failed[wm->unid]++;
    }
    return sent;
}

static void report(int remote, const Remote *wm, const char *what)
{
    heap_iblock memory;

    __lwp_heap_getinfo(&__wkspace_heap, &memory);
    SYS_Report("Wii Remote %d: %s; tried %u, failed %u, battery %u, state %x, memory %u\n", remote + 1, what,
               started[remote], failed[remote], wm->battery_level, wm->state, (unsigned)memory.free_size);
}

/* Once per frame for a connected remote. */
void nunchuk_link_check(int remote, unsigned extension)
{
    static struct { unsigned extension, frames, stuck, failed; const void *command; bool known; } all[REMOTES];
    typeof(all[0]) *s = &all[remote];
    Remote *wm = remotes[remote];
    struct cmd_blk_t *command;
    u32 level;

    if (!wm)
        return;
    if (test_script_nunchuk_drops()) {
        level = IRQ_Disable();
        wiiuse_disable_expansion(wm);
        IRQ_Restore(level);
    }
    if (!s->known || extension != s->extension) {
        report(remote, wm, extension == WPAD_EXP_NUNCHUK ? "Nunchuk works" : extension == WPAD_EXP_NONE ? "no Nunchuk"
                                                                                                    : "other extension");
        s->known = true;
        s->extension = extension;
        s->stuck = 0;
    }
    if (extension != WPAD_EXP_NONE || ++s->frames < ASK_EVERY)
        return;
    s->frames = 0;
    if (failed[remote] != s->failed && (failed[remote] < 5 || failed[remote] / 20 != s->failed / 20))
        report(remote, wm, "reading the Nunchuk failed");
    s->failed = failed[remote];

    level = IRQ_Disable();
    command = (struct cmd_blk_t *)wm->cmd_head;
    if (command && command == s->command)
        s->stuck++;
    else
        s->stuck = 0;
    s->command = command;
    if (s->stuck >= STUCK_AFTER) { /* an answer got lost: ask the same again */
        command->state = CMD_READY;
        wiiuse_send_next_command(wm);
    } else if (!command) {
        clear_state(wm, HANDSHAKE | FAILED);
        wiiuse_status(wm, NULL);
    }
    IRQ_Restore(level);
    if (s->stuck >= STUCK_AFTER) {
        report(remote, wm, "no answer, asked again");
        s->stuck = 0;
    }
}
