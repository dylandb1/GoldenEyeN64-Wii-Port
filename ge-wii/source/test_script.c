/* test_script.c: see test_script.h. */
#include "test_script.h"

#include <stdio.h>
#include <string.h>

_Bool game_campaign_wants_start(void); /* game_glue.c */

#define MAX_ACTIONS 64

static struct { unsigned from, count; unsigned buttons; int x, y; } actions[MAX_ACTIONS];
static struct { unsigned from, count; char kind; unsigned buttons; int x, y; } remote_actions[MAX_ACTIONS];
static int action_count, remote_count, level, weapon;
static bool measure, pink;
static unsigned camera_from, nunchuk_from, nunchuk_fails;
static int campaign, campaign_difficulty;
static unsigned parade_from, parade_every;
static unsigned wander_from, wander_remote;
static uint32_t wander_seed;
static unsigned travel_from, travel_every, travel_stops, travel_skip;
static unsigned weapon_frame, profile_frame, stop_frame;
static unsigned show_every, show_from;

#ifdef COOP
static typeof(actions[0]) second_actions[MAX_ACTIONS];
static struct { unsigned frame; char what[16]; int a, b; } events[MAX_ACTIONS];
static int second_count, event_count, coop = -1, characters[2] = {0, 1};
static bool films;
#endif

uint32_t test_frame;

void test_script_load(const char *path)
{
    FILE *file = fopen(path, "r");
    char line[128];

    if (!file)
        return;
    while (fgets(line, sizeof(line), file)) {
        typeof(actions[0]) a = {0, 0, 0, 0, 0};

        if (strncmp(line, "measure", 7) == 0) {
            measure = true;
            continue;
        }
        if (strncmp(line, "pink", 4) == 0) {
            pink = true;
            continue;
        }
        if (sscanf(line, "level %d", &level) == 1 ||
            sscanf(line, "profile %u", &profile_frame) == 1 ||
            sscanf(line, "nunchuk %u %u", &nunchuk_from, &nunchuk_fails) == 2 ||
            sscanf(line, "camera %u", &camera_from) == 1 ||
            sscanf(line, "stop %u", &stop_frame) == 1 ||
            sscanf(line, "wander %u %u %u", (unsigned *)&wander_seed, &wander_from, &wander_remote) >= 2 ||
            sscanf(line, "tour %u %u %u %u", &travel_from, &travel_every, &travel_stops, &travel_skip) >= 3 ||
            sscanf(line, "campaign %d %d", &campaign, &campaign_difficulty) == 2 ||
            sscanf(line, "weapons %u %u", &parade_from, &parade_every) == 2 ||
            sscanf(line, "weapon %u %d", &weapon_frame, &weapon) >= 1 ||
            sscanf(line, "show %u %u", &show_every, &show_from) >= 1)
            continue;
#ifdef COOP
        if (sscanf(line, "coop %d %d %d", &coop, &characters[0], &characters[1]) >= 1)
            continue;
        if (strncmp(line, "films", 5) == 0) {
            films = true;
            continue;
        }
        if (strncmp(line, "do ", 3) == 0) {
            typeof(events[0]) *e = &events[event_count];

            if (event_count < MAX_ACTIONS && sscanf(line, "do %u %15s %d %d", &e->frame, e->what, &e->a, &e->b) >= 2)
                event_count++;
            continue;
        }
        if (line[0] == '2') {
            if ((sscanf(line, "2button %u %u %x", &a.from, &a.count, &a.buttons) == 3 ||
                 sscanf(line, "2stick %u %u %d %d", &a.from, &a.count, &a.x, &a.y) == 4) &&
                second_count < MAX_ACTIONS)
                second_actions[second_count++] = a;
            continue;
        }
#endif
        if (line[0] == 'r' || strncmp(line, "point", 5) == 0) {
            typeof(remote_actions[0]) r = {0, 0, 0, 0, 0, 0};

            if (sscanf(line, "point %u %u %d %d", &r.from, &r.count, &r.x, &r.y) == 4)
                r.kind = 'p';
            else if (sscanf(line, "rstick %u %u %d %d", &r.from, &r.count, &r.x, &r.y) == 4)
                r.kind = 's';
            else if (sscanf(line, "rbutton %u %u %x", &r.from, &r.count, &r.buttons) == 3)
                r.kind = 'b';
            if (r.kind && remote_count < MAX_ACTIONS)
                remote_actions[remote_count++] = r;
            continue;
        }
        if ((sscanf(line, "button %u %u %x", &a.from, &a.count, &a.buttons) == 3 ||
             sscanf(line, "stick %u %u %d %d", &a.from, &a.count, &a.x, &a.y) == 4) &&
            action_count < MAX_ACTIONS)
            actions[action_count++] = a;
    }
    fclose(file);
}

bool test_script_campaign(int *start, int *difficulty)
{
    *start = campaign;
    *difficulty = campaign_difficulty;
    return campaign;
}

#ifdef COOP
int test_script_coop(void) { return coop; }
int test_script_films(void) { return films; }
const int *test_script_characters(void) { return characters; }

const char *test_script_event(int *a, int *b)
{
    for (int i = 0; i < event_count; i++)
        if (events[i].frame && test_frame >= events[i].frame) {
            events[i].frame = 0;
            *a = events[i].a;
            *b = events[i].b;
            return events[i].what;
        }
    return NULL;
}
#endif
bool test_script_camera_breaks(void) { return camera_from && test_frame == camera_from; }
bool test_script_nunchuk_drops(void) { return nunchuk_from && test_frame == nunchuk_from; }
bool test_script_nunchuk_fails(void) { return nunchuk_fails && nunchuk_fails--; }
bool test_script_pink(void) { return pink; }
bool test_script_measures(void) { return measure; }
unsigned test_script_profile_frame(void) { return profile_frame; }
int test_script_level(void) { return level; }
bool test_script_stops(void) { return stop_frame && test_frame >= stop_frame; }

/* ---- "wander": a test player that just does something ---- */

#define WANDER_WEAPONS 29 /* up to and including the remote mine */

typedef struct { unsigned until; int stick_x, stick_y; bool shoot, act, aim, crouch, next, pause; float x, y; } Wander;

static int chance(int below)
{
    wander_seed ^= wander_seed << 13;
    wander_seed ^= wander_seed >> 17;
    wander_seed ^= wander_seed << 5;
    return wander_seed % below;
}

bool test_script_wanders(void) { return wander_seed && test_frame >= wander_from; }

static const Wander *wander(int player)
{
    static Wander all[4];
    Wander *w = &all[player];

    if (test_frame < w->until)
        return w;
    w->until = test_frame + 10 + chance(80);
    w->stick_y = chance(5) ? 80 : chance(161) - 80;
    w->stick_x = chance(3) ? 0 : chance(161) - 80;
    w->x = chance(3) ? (chance(121) - 60) / 100.0f : (chance(201) - 100) / 100.0f;
    w->y = chance(6) ? (chance(81) - 40) / 100.0f : (chance(201) - 100) / 100.0f;
    w->shoot = !chance(3);
    w->act = !chance(4);
    w->aim = !chance(8);
    w->crouch = !chance(12);
    w->next = !chance(20);
    w->pause = !chance(100);
    return w;
}

static bool pulse(bool on) { return on && test_frame % 8 < 3; }

bool test_script_travel(int *stop, int *stops, int *skip)
{
    if (!travel_every || test_frame < travel_from || (test_frame - travel_from) % travel_every)
        return false;
    *stop = (test_frame - travel_from) / travel_every;
    *stops = travel_stops;
    *skip = travel_skip;
    return *stop < *stops;
}

/* Gives the weapon from "weapon <frame> <number>" once, otherwise 0. */
int test_script_weapon(void)
{
    int result = test_frame >= weapon_frame ? weapon : 0;

    if (parade_every && test_frame >= parade_from && (test_frame - parade_from) % parade_every == 0)
        return 1 + (test_frame - parade_from) / parade_every;
    if (result)
        weapon = 0;
    else if (test_script_wanders() && test_frame % 400 == 0)
        result = 1 + chance(WANDER_WEAPONS);
    return result;
}

bool test_script_shows_frame(void)
{
    return !show_every || (test_frame >= show_from && test_frame % show_every == 0);
}

void test_script_input(int pad, uint16_t *buttons, int8_t *x, int8_t *y)
{
    if (test_script_wanders() && !(pad == 0 && wander_remote)) {
        const Wander *w = wander(pad);

        *x = chance(3) ? w->x * 60 : *x;
        *y = w->stick_y;
        *buttons |= (w->shoot ? 0x2000 : 0) | (pulse(w->act) ? 0x4000 : 0) | (w->aim ? 0x0010 : 0) |
                    (pulse(w->next) ? 0x8000 : 0) | (pulse(w->pause) ? 0x1000 : 0) |
                    (w->stick_x > 40 ? 1 : w->stick_x < -40 ? 2 : 0) | (w->crouch ? 4 : 0);
        return;
    }
#ifdef COOP
    for (int i = 0; pad == 1 && i < second_count; i++)
        if (test_frame - second_actions[i].from < second_actions[i].count) {
            *buttons |= second_actions[i].buttons;
            if (second_actions[i].x || second_actions[i].y) {
                *x = second_actions[i].x;
                *y = second_actions[i].y;
            }
        }
#endif
    if (pad)
        return;
    if (campaign && test_frame > 400 && game_campaign_wants_start() && test_frame % 40 < 4)
        *buttons |= 0x1000;
    for (int i = 0; i < action_count; i++) {
        if (test_frame - actions[i].from >= actions[i].count)
            continue;
        *buttons |= actions[i].buttons;
        if (actions[i].x || actions[i].y) {
            *x = actions[i].x;
            *y = actions[i].y;
        }
    }
}

bool test_script_remote(TestRemote *out)
{
    memset(out, 0, sizeof(*out));
    for (int i = 0; i < remote_count; i++) {
        if (test_frame - remote_actions[i].from >= remote_actions[i].count)
            continue;
        out->buttons |= remote_actions[i].buttons;
        if (remote_actions[i].kind == 'p') {
            out->pointing = true;
            out->x = remote_actions[i].x / 100.0f;
            out->y = remote_actions[i].y / 100.0f;
        } else if (remote_actions[i].kind == 's') {
            out->stick_x = remote_actions[i].x;
            out->stick_y = remote_actions[i].y;
        }
    }
    if (test_script_wanders() && wander_remote) {
        const Wander *w = wander(0);

        out->pointing = true;
        out->x = w->x;
        out->y = w->y;
        out->stick_x = w->stick_x;
        out->stick_y = w->stick_y;
        out->buttons = (w->shoot ? 0x4 : 0) | (pulse(w->act) ? 0x8 : 0) | (w->aim ? 0x10000 : 0) |
                       (w->crouch ? 0x20000 : 0) | (pulse(w->next) ? 0x1000 : 0) | (pulse(w->pause) ? 0x80 : 0);
    }
    return remote_count > 0 || wander_remote;
}
