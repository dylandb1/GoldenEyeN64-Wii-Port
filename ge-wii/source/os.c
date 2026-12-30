/*
 * os.c: the N64's threads, messages and clock, built on those of the Wii.
 *
 * All waiting threads sleep in the same queue. Every message wakes them and each one
 * checks whether its own mailbox has changed. There are only a few threads, so that
 * costs next to nothing, and the N64 code may create mailboxes without cleaning them up.
 */
#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <string.h>
#include <tuxedo/thread.h>

#include "n64_os.h"

#define MESG_BLOCK    1
#define IM_ALL        0x003FFF01u
#define IM_NONE       0x00000001u
#define MAX_THREADS   8
#define MAX_TIMERS    8
#define THREAD_IDLE   1

int32_t osTvType = 1; /* NTSC */
uint64_t osClockRate = 62500000ull;

/* ---- Messages ---- */

static lwpq_t waiters = LWP_TQUEUE_NULL;
static struct { N64MesgQueue *queue; void *message; } events[N64_EVENT_COUNT], retrace;

static void wait_for_change(void)
{
    if (waiters == LWP_TQUEUE_NULL)
        LWP_InitQueue(&waiters);
    LWP_ThreadSleep(waiters);
}

static void announce_change(void)
{
    if (waiters != LWP_TQUEUE_NULL)
        LWP_ThreadBroadcast(waiters);
}

void osCreateMesgQueue(N64MesgQueue *queue, void **messages, int32_t capacity)
{
    memset(queue, 0, sizeof(*queue));
    queue->messages = messages;
    queue->capacity = capacity;
}

int32_t osSendMesg(N64MesgQueue *queue, void *message, int32_t flag)
{
    uint32_t level = IRQ_Disable();

    while (queue->valid_count >= queue->capacity) {
        if (flag != MESG_BLOCK) {
            IRQ_Restore(level);
            return -1;
        }
        wait_for_change();
    }
    queue->messages[(queue->first + queue->valid_count) % queue->capacity] = message;
    queue->valid_count++;
    announce_change();
    IRQ_Restore(level);
    return 0;
}

int32_t osRecvMesg(N64MesgQueue *queue, void **message, int32_t flag)
{
    uint32_t level = IRQ_Disable();

    while (queue->valid_count == 0) {
        if (flag != MESG_BLOCK) {
            IRQ_Restore(level);
            return -1;
        }
        wait_for_change();
    }
    if (message)
        *message = queue->messages[queue->first];
    queue->first = (queue->first + 1) % queue->capacity;
    queue->valid_count--;
    announce_change();
    IRQ_Restore(level);
    return 0;
}

void osSetEventMesg(uint32_t event, N64MesgQueue *queue, void *message)
{
    if (event < N64_EVENT_COUNT) {
        events[event].queue = queue;
        events[event].message = message;
    }
}

void os_send_event(int event)
{
    if (events[event].queue)
        osSendMesg(events[event].queue, events[event].message, 0);
}

void osViSetEvent(N64MesgQueue *queue, void *message, uint32_t every)
{
    (void)every; /* the game always asks for every screen refresh */
    retrace.message = message;
    retrace.queue = queue;
}

void os_on_retrace(void)
{
    if (retrace.queue)
        osSendMesg(retrace.queue, retrace.message, 0);
}

/* The game only switches interrupts off to be left alone for a moment. */
uint32_t osSetIntMask(uint32_t mask)
{
    static uint32_t on; /* the value libogc uses for "on" */
    uint32_t was_on = IRQ_Disable();

    if (was_on)
        on = was_on;
    if (mask == IM_ALL)
        IRQ_Restore(on);
    return was_on ? IM_ALL : IM_NONE;
}

/* ---- Threads ---- */

typedef struct {
    const void *key; /* address of the OSThread in the game */
    lwp_t handle;
    void (*entry)(void *);
    void *argument;
    int32_t id, priority;
    const KThread *state;
} Thread;

/* The N64 stacks are too small for the Wii libraries, so we provide our own space. */
#define STACK_SIZE (128 * 1024)
static uint8_t stacks[MAX_THREADS][STACK_SIZE] __attribute__((aligned(32)));
static Thread threads[MAX_THREADS];
static int thread_count;

/* N64: 0 to 255, 0 to 40 in use. Wii: 0 to 127, the main program has 64. */
static u8 wii_priority(int32_t priority)
{
    return 65 + (priority > 50 ? 50 : priority);
}

static Thread *find_thread(const void *key)
{
    for (int i = 0; i < thread_count; i++)
        if (threads[i].key == key)
            return &threads[i];
    return NULL;
}

static void *run_thread(void *argument)
{
    Thread *thread = argument;

    thread->state = KThreadGetSelf();
    thread->entry(thread->argument);
    return NULL;
}

/* Shows where each thread is: the place, and who called that function. */
void os_show_threads(void)
{
    for (int i = 0; i < thread_count; i++) {
        const KThread *state = threads[i].state;
        const uint32_t *frame;

        if (!state)
            continue;
        SYS_Report("thread %d state %d: %08x %08x", (int)threads[i].id, state->state,
                   (unsigned)state->ctx.pc, (unsigned)state->ctx.lr);
        frame = (const uint32_t *)state->ctx.gpr[1];
        for (int n = 0; n < 9 && (uint32_t)frame >= 0x80003000 &&
                        (uint32_t)frame < 0x81800000; n++) {
            SYS_Report(" %08x", (unsigned)frame[1]);
            frame = (const uint32_t *)frame[0];
        }
        SYS_Report("\n");
    }
}

void osCreateThread(void *key, int32_t id, void (*entry)(void *), void *argument,
                    void *stack, int32_t priority)
{
    Thread *thread;

    (void)stack;
    if (thread_count == MAX_THREADS) {
        SYS_Report("os: too many threads\n");
        return;
    }
    thread = &threads[thread_count++];
    *thread = (Thread){key, LWP_THREAD_NULL, entry, argument, id, priority, NULL};
}

void osStartThread(void *key)
{
    Thread *thread = find_thread(key);

    /* The N64 needed a thread for doing nothing; the Wii takes care of that itself. */
    if (!thread || thread->id == THREAD_IDLE || thread->handle != LWP_THREAD_NULL)
        return;
    SYS_Report("os: start thread %d\n", (int)thread->id);
    if (LWP_CreateThread(&thread->handle, run_thread, thread, stacks[thread - threads],
                         STACK_SIZE, wii_priority(thread->priority)) < 0)
        SYS_Report("os: thread %d does not start\n", (int)thread->id);
}

void osSetThreadPri(void *key, int32_t priority)
{
    Thread *thread = key ? find_thread(key) : NULL;

    if (!key)
        LWP_SetThreadPriority(LWP_THREAD_NULL, wii_priority(priority));
    else if (thread && thread->handle != LWP_THREAD_NULL)
        LWP_SetThreadPriority(thread->handle, wii_priority(priority));
}

void osStopThread(void *key)
{
    Thread *thread = key ? find_thread(key) : NULL;

    LWP_SuspendThread(thread ? thread->handle : LWP_GetSelf());
}

void osYieldThread(void)
{
    LWP_YieldThread();
}

/* ---- Clock ---- */

/* The N64 counts 46,875,000 times per second, the Wii 60,750,000 times: 125 against 162. */
uint64_t osGetTime(void)
{
    uint64_t ticks = gettime();

    return ticks / 162 * 125 + ticks % 162 * 125 / 162;
}

uint32_t osGetCount(void)
{
    return (uint32_t)osGetTime();
}

static struct { syswd_t alarm; bool made; N64MesgQueue *queue; void *message; } timers[MAX_TIMERS];

static void timer_fired(syswd_t alarm, void *argument)
{
    int i = (int)argument;

    (void)alarm;
    osSendMesg(timers[i].queue, timers[i].message, 0);
}

int32_t osSetTimer(void *timer, uint64_t delay, uint64_t interval, N64MesgQueue *queue,
                   void *message)
{
    static int next;
    uint64_t nanoseconds = delay * 64 / 3; /* 1 / 46.875 MHz = 21.33 ns */
    struct timespec when = {nanoseconds / 1000000000ull, nanoseconds % 1000000000ull};
    int i = next;

    (void)timer;
    if (interval)
        SYS_Report("os: repeating timer is not supported\n");
    next = (next + 1) % MAX_TIMERS;
    if (!timers[i].made)
        timers[i].made = SYS_CreateAlarm(&timers[i].alarm) >= 0;
    timers[i].queue = queue;
    timers[i].message = message;
    return SYS_SetAlarm(timers[i].alarm, &when, timer_fired, (void *)i);
}

/* ---- Memory ---- */

uint32_t osVirtualToPhysical(void *address)
{
    return (uint32_t)address & 0x1FFFFFFF;
}

/* The processor does everything, so the cache is always right. */
void osInvalDCache(void *address, int32_t size) { (void)address; (void)size; }
void osInvalICache(void *address, int32_t size) { (void)address; (void)size; }
void osWritebackDCache(void *address, int32_t size) { (void)address; (void)size; }
void osWritebackDCacheAll(void) {}
void bcopy(const void *source, void *target, size_t size) { memmove(target, source, size); }
void bzero(void *target, size_t size) { memset(target, 0, size); }
