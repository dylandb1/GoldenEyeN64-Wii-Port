/*
 * crash_report.c: after a crash, puts the place and the call chain on the screen and in the log.
 *
 * Writing to a card is not possible from within the crash itself. So we only stop the crashed
 * thread, and let the main thread (main.c) write the log and show the message.
 */
#include <gccore.h>
#include <ogc/machine/processor.h>
#include <stdarg.h>
#include <stdio.h>
#include <tuxedo/ppc/exception.h>

#include "crash_report.h"
#include "wii_video.h"

#define MAX_CALLS 24

static PPCExcptPanicFn show_on_screen;
static lwp_t main_thread;
static char text[2048];
static size_t text_used;
static volatile bool crashed;
static uint8_t halt_stack[8 * 1024] __attribute__((aligned(32)));

static bool in_memory(uint32_t address)
{
    return address >= 0x80003000 && address < 0x81800000 && (address & 3) == 0;
}

static void add(const char *format, ...)
{
    char line[128];
    va_list args;

    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    video_log("%s", line);
    text_used += snprintf(text + text_used, sizeof(text) - text_used, "%s", line);
    if (text_used >= sizeof(text))
        text_used = sizeof(text) - 1;
}

/* This is where the crashed thread continues: it gives way to the main thread and stops. */
static void halt(void)
{
    LWP_SetThreadPriority(main_thread, LWP_PRIO_HIGHEST);
    crashed = true;
    for (;;)
        LWP_SuspendThread(LWP_GetSelf());
}

static void report(unsigned kind, PPCContext *context)
{
    static bool busy;
    uint32_t *frame = (uint32_t *)context->gpr[1];

    if (busy) { /* a second crash: do not go on forever */
        show_on_screen(kind, context);
        return;
    }
    busy = true;
    add("CRASH kind %u at %08x, from %08x, data address %08x\n", kind,
        (unsigned)context->pc, (unsigned)context->lr, (unsigned)mfspr(19));
    for (int i = 0; i < 32; i += 8)
        add(" r%-2d %08x %08x %08x %08x %08x %08x %08x %08x\n", i,
            (unsigned)context->gpr[i], (unsigned)context->gpr[i + 1],
            (unsigned)context->gpr[i + 2], (unsigned)context->gpr[i + 3],
            (unsigned)context->gpr[i + 4], (unsigned)context->gpr[i + 5],
            (unsigned)context->gpr[i + 6], (unsigned)context->gpr[i + 7]);
    add(" chain");
    for (int i = 0; i < MAX_CALLS && in_memory((uint32_t)frame); i++) {
        add("%s%08x", i % 8 == 0 && i ? "\n       " : " ", (unsigned)frame[1]);
        frame = (uint32_t *)frame[0];
    }
    add("\n");
    /* During an interrupt or in the main thread itself nothing can continue: screen only. */
    /* EE: interrupts are on; RI: the processor can continue afterwards. */
    if ((context->msr & (MSR_EE | MSR_RI)) != (MSR_EE | MSR_RI) || LWP_GetSelf() == main_thread) {
        show_on_screen(kind, context);
        return;
    }
    context->pc = (uint32_t)halt;
    context->gpr[1] = (uint32_t)halt_stack + sizeof(halt_stack) - 64;
    *(uint32_t *)context->gpr[1] = 0;
}

const char *crash_report_text(void) { return crashed ? text : NULL; }

void crash_report_init(void)
{
    main_thread = LWP_GetSelf();
    show_on_screen = PPCExcptCurPanicFn;
    PPCExcptCurPanicFn = report;
}
