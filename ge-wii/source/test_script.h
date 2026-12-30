/*
 * test_script.h: lets the game control itself, for tests.
 *
 * If there is a file goldeneye/test.txt next to the ROM, the game follows it. Lines:
 *   level 33              start in this level right away (33 = Dam)
 *   show 30 1200          show every 30th frame, from frame 1200
 *   button 400 10 1000    from frame 400, for 10 frames, N64 buttons (hex; 1000 = Start)
 *   stick 500 60 0 70     from frame 500, for 60 frames, stick x and y (-80 to 80)
 *   weapon 500 8          give weapon 8 from frame 500; -1 puts Bond on the tank, -2 crashes the game
 *   point 500 60 40 -20   from frame 500, for 60 frames, point with a Wii Remote (-100 to 100, y down)
 *   rbutton 500 10 4      the same for the buttons of the Wii Remote (hex, numbers of WPAD_BUTTON_...)
 *   rstick 500 60 0 70    the same for the stick of the Nunchuk
 *   coop 0 [3 9]          only in the co-op game: start with two players, at difficulty 0, as characters 3 and 9
 *   films                 only in the co-op game, with "coop": do not skip the films of the mission
 *   2button, 2stick       only in the co-op game: button and stick for the second player
 *   do 900 kill 1 0       only in the co-op game: see coop_test in coop/coop.c
 *   camera 900            at frame 900 the camera of the real Wii Remote gets the wrong form, as after signing on again
 *   nunchuk 900 5         at frame 900 the real Nunchuk drops out, and then reading it fails 5 times
 *   campaign 34 0         completes missions one after another from level 34, at difficulty 0
 *   weapons 700 80        from frame 700 the next weapon every 80 frames
 *   tour 700 40 60        from frame 700 to another place in the level every 40 frames, 60 places
 *   tour 700 40 60 30     the same, from place 30
 *   wander 7 700 1        play at random from frame 700, invincible and with ever changing weapons;
 *                         7 seeds the random numbers, 1 = with a Wii Remote and 0 = with all controllers
 */
#ifndef TEST_SCRIPT_H
#define TEST_SCRIPT_H

#include <stdbool.h>
#include <stdint.h>

extern uint32_t test_frame; /* number of the current frame */

void test_script_load(const char *path);
bool test_script_measures(void); /* "measure": count the processor's free time (slows down Dolphin) */
unsigned test_script_profile_frame(void);
int test_script_level(void);
bool test_script_stops(void); /* "stop <frame>": as if RESET was pressed */
int test_script_coop(void);
int test_script_films(void);
const int *test_script_characters(void); /* -1: not */
const char *test_script_event(int *a, int *b); /* NULL: nothing to do now */
bool test_script_campaign(int *level, int *difficulty);
bool test_script_pink(void); /* "pink": an empty screen is pink, so that holes stand out */
bool test_script_camera_breaks(void);
bool test_script_nunchuk_drops(void);
bool test_script_nunchuk_fails(void);
bool test_script_travel(int *stop, int *stops, int *skip); /* on to the next place now? */
int test_script_weapon(void); /* 0: just start normally */
bool test_script_shows_frame(void);
bool test_script_wanders(void);
void test_script_input(int pad, uint16_t *buttons, int8_t *x, int8_t *y);

/* If the script mentions a Wii Remote, it takes part as the first Remote. */
typedef struct { uint32_t buttons; int stick_x, stick_y; bool pointing; float x, y; } TestRemote;
bool test_script_remote(TestRemote *out);

#endif
