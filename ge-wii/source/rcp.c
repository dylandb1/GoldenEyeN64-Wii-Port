/*
 * rcp.c: plays the part of the N64's graphics chip, video chip and audio chip.
 *
 * The game's scheduler (sched.c) hands over its tasks here. A drawing task goes to the
 * translator, an audio task to the mixer. Then we report "done", as the chip did.
 */
#define Vtx OgcVtx /* here the name Vtx belongs to the N64 */
#include <gccore.h>
#undef Vtx
#include <ogc/lwp_watchdog.h>

#include "audio.h"
#include "fast3d_gx.h"
#include "n64_os.h"
#include "rdp.h"
#include "test_script.h"
#include "wii_video.h"

void game_report_player(void); /* game_glue.c */
#ifdef COOP /* coop.c */
void coop_test_report(void);
void coop_test(const char *what, int a, int b);
#endif
void game_give_weapon(int item);
void game_campaign(int level, int difficulty);
void game_travel(int stop, int stops, int skip);
void profile_on_frame(void); /* profile.c */
extern volatile uint64_t free_ticks; /* main.c */
extern int32_t current_menu, g_StageNum; /* front.c and boss.c, only for the log */

static void *current_frame, *next_frame;
static bool black = true;
static volatile bool new_level;
static volatile unsigned retraces;
static unsigned late_frames, longest_wait; /* frames that stayed longer than 1/60 second */
static uint64_t audio_ticks;
static uint64_t translate_ticks, draw_ticks, second_start; /* for measuring the speed */

/* The game calls this when loading a level, also when you restart the same level. */
void wii_level_loaded(void) { new_level = true; }

void osSpTaskLoad(N64Task *task) { (void)task; }

void osSpTaskStartGo(N64Task *task)
{
    static int old_menu = -2, old_stage;
    unsigned frame = test_frame;

    if (task->type == N64_TASK_GFX) {
        uint64_t start = gettime();
        Fast3dStats stats;

        if (new_level) { /* the same place may now hold another texture */
            new_level = false;
            rdp_forget_textures();
        }
        stats = fast3d_run(task->data_ptr);

        translate_ticks += gettime() - start;
        int first, difficulty;

        if (test_script_campaign(&first, &difficulty))
            game_campaign(first, difficulty);
#ifdef COOP
        {
            int a = 0, b = 0;
            const char *what;

            while ((what = test_script_event(&a, &b)))
                coop_test(what, a, b);
        }
#endif
        if (test_script_level() || test_script_wanders()) {
            int weapon = test_script_weapon(), stop, stops, skip;

            if (test_script_travel(&stop, &stops, &skip))
                game_travel(stop, stops, skip);

            if (weapon)
                game_give_weapon(weapon);
        }
        if (frame % 60 == 0) {
            static uint64_t old_free;
            AudioStats sound;
            uint64_t now = gettime();

            SYS_Report("frame %u: %u frames per second; per frame %u us translating (%u textures, %u settings), %u us waiting for GX; %u textures chosen, %u new, %u draws\n",
                       frame, (unsigned)(60000 / (ticks_to_millisecs(now - second_start) + 1)),
                       (unsigned)ticks_to_microsecs(translate_ticks / 60),
                       (unsigned)ticks_to_microsecs(stats.texture_ticks),
                       (unsigned)ticks_to_microsecs(stats.mode_ticks),
                       (unsigned)ticks_to_microsecs(draw_ticks / 60), (unsigned)stats.binds,
                       (unsigned)rdp_texture_misses, (unsigned)stats.flushes);
            SYS_Report("smooth: %u of 60 frames late, longest stayed %u/60 second, processor %u%% busy\n",
                       late_frames, longest_wait,
                       100 - (unsigned)((free_ticks - old_free) * 100 / (now - second_start)));
            old_free = free_ticks;
            sound = audio_stats();
            SYS_Report("sound: %u us per frame, ran out %u times, at least %u values ready\n",
                       (unsigned)ticks_to_microsecs(audio_ticks / 60), (unsigned)sound.underruns, (unsigned)sound.lowest);
            audio_ticks = 0;
            late_frames = longest_wait = 0;
            second_start = now;
            translate_ticks = draw_ticks = 0;
            rdp_texture_misses = 0;
            if (test_script_level())
                game_report_player();
#ifdef COOP
            coop_test_report();
#endif
        }
        if (frame < 5 || frame % 60 == 0)
            SYS_Report("frame %u: %u commands, %u points, %u triangles, %u rectangles, %u unknown, %u us\n",
                       frame, (unsigned)stats.commands, (unsigned)stats.vertices,
                       (unsigned)stats.triangles, (unsigned)stats.rectangles, (unsigned)stats.unknown,
                       (unsigned)ticks_to_microsecs(gettime() - start));
        if (frame == 2 || frame % 300 == 299)
            for (int i = 0; i < 256; i++)
                if (stats.seen[i])
                    SYS_Report("  command %02x: %u times\n", i, stats.seen[i]);
        if (current_menu != old_menu || g_StageNum != old_stage) {
            old_menu = current_menu;
            old_stage = g_StageNum;
            SYS_Report("frame %u: menu %d, level %d\n", frame, (int)old_menu, (int)old_stage);
        }
        profile_on_frame();
        test_frame++;
        os_send_event(N64_EVENT_SP);
        os_send_event(N64_EVENT_DP);
    } else {
        uint64_t start = gettime();

        audio_run(task->data_ptr, task->data_size);
        audio_ticks += gettime() - start;
        os_send_event(N64_EVENT_SP);
    }
}

void osSpTaskYield(void) {}
int32_t osSpTaskYielded(N64Task *task) { (void)task; return 0; }
int32_t osDpSetNextBuffer(void *buffer, uint64_t size) { (void)buffer; (void)size; return 0; }
void osDpSetStatus(uint32_t status) { (void)status; }
void osDpGetCounters(uint32_t *counters) { counters[0] = counters[1] = counters[2] = counters[3] = 0; }

/* ---- Video ---- */

/* With make TRACE=1: shows every two seconds where all threads are. */
#ifdef TRACE
#define trace(count) do { static int n; (void)(count); if (++n % 60 == 0) os_show_threads(); } while (0)
#else
#define trace(count) ((void)(count))
#endif

static void on_retrace(u32 count)
{
    trace(count);
    retraces++;
    current_frame = next_frame;
    os_on_retrace();
}

void osCreateViManager(int32_t priority)
{
    (void)priority;
    VIDEO_SetPostRetraceCallback(on_retrace);
}

void osViSwapBuffer(void *frame)
{
    static unsigned last_retrace;
    unsigned waited = retraces - last_retrace;
    uint64_t start = gettime();

    last_retrace += waited;
    if (waited > 1)
        late_frames++;
    if (waited > longest_wait)
        longest_wait = waited;
    if (test_script_shows_frame())
        video_swap();
    else
        video_discard();
    draw_ticks += gettime() - start;
    next_frame = frame;
}

void *osViGetCurrentFramebuffer(void) { return current_frame; }
void *osViGetNextFramebuffer(void) { return next_frame; }

void osViBlack(uint8_t enable)
{
    if (black != (enable != 0)) {
        black = enable != 0;
        VIDEO_SetBlack(black);
        VIDEO_Flush();
    }
}

/* The Wii chooses its own video mode; the translator does the scaling. */
void osViSetMode(void *mode) { (void)mode; }
void osViSetSpecialFeatures(uint32_t features) { (void)features; }
void osViSetXScale(float scale) { (void)scale; }
void osViSetYScale(float scale) { (void)scale; }
void osViRepeatLine(uint8_t enable) { (void)enable; }
