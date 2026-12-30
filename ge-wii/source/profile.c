/*
 * profile.c: checks thousands of times per second where the processor is ("profile <frame>" in a
 * test file) and puts those places in the log. tools/profile.sh turns them into function names.
 */
#include <gccore.h>
#include <tuxedo/thread.h>

#include "test_script.h"

#define SAMPLES 12000

static uint32_t samples[SAMPLES];
static volatile int count;
static syswd_t alarm;

static void take_sample(syswd_t id, void *argument)
{
    const KThread *thread = KThreadGetSelf();

    (void)argument;
    if (count < SAMPLES)
        samples[count++] = thread->ctx.pc;
    else
        SYS_CancelAlarm(id);
}

void profile_on_frame(void)
{
    static const struct timespec every = {0, 53000};
    static bool started, reported;

    if (!started && test_script_profile_frame() && test_frame >= test_script_profile_frame()) {
        started = true;
        SYS_CreateAlarm(&alarm);
        SYS_SetPeriodicAlarm(alarm, &every, &every, take_sample, NULL);
    }
    if (started && !reported && count == SAMPLES) {
        reported = true;
        for (int i = 0; i < SAMPLES; i += 8)
            SYS_Report("profile %08x %08x %08x %08x %08x %08x %08x %08x\n", (unsigned)samples[i],
                       (unsigned)samples[i + 1], (unsigned)samples[i + 2], (unsigned)samples[i + 3],
                       (unsigned)samples[i + 4], (unsigned)samples[i + 5], (unsigned)samples[i + 6],
                       (unsigned)samples[i + 7]);
        SYS_Report("profile done\n");
    }
}
