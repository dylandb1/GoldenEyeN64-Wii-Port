/*
 * coop_film.c: the film before and after a mission, with both players in it.
 *
 * A film is not a recording: the game moves a camera around, and a script moves the body of the player.
 * In co-op the films get the whole screen. The first player ("the star") does what Bond would do, and
 * the other one does the same a moment later, a step to the side.
 */
#include <ultra64.h>
#include <bondgame.h>
#include "game/player.h"
#include "game/stan.h"
#include "game/bondview.h"
#include "game/chr.h"
#include "game/chrai.h"
#include "game/chraction.h"
#include "game/gun.h"
#include "game/lv.h"
#include "game/model.h"
#include <boss.h>
#include <joy.h>
#include <math.h>


void objFreePermanently(ObjectRecord *obj, bool free_prop);
void bondviewAdvanceCameraMode(void);
void bondviewSetCameraMode(s32 mode);
void chrlvMergeKneelToStand(ChrRecord *self, f32 merge);
f32 getsubroty(Model *model);
void setsubroty(Model *model, f32 angle);
void getsuboffset(Model *model, coord3d *offset);
void setsuboffset(Model *model, coord3d *offset);
f32 atan2f(f32 x, f32 z);

bool coop_films = TRUE; /* the tests go without, unless they ask for it */

static int star;

#define DELAY 6 /* pictures */
#define JUMP_DELAY 40 /* from the dam one jumps after the other */
#define STEP  70
#define GROUND_SMOOTH 0.100000024f /* as in chr.c */

typedef struct {
    u8 animation[sizeof(Model) - __builtin_offsetof(Model, anim)];
    coord3d pos;
    StandTile *tile;
    f32 angle, ground, manground;
    ModelRwData_HeaderRecord root;
    u32 flags;
} Moment;

static Moment moments[JUMP_DELAY];
static int moment_count, delay = DELAY;
static coord3d apart;  /* before the mission: from the star to the other one */
static coord3d beside; /* after the mission: x to the right, z to the front */
static bool beside_known;
static bool looks_on; /* the last film: the other one leaves the star and Natalya alone */

bool coop_film(void)
{
    if (!coop_on)
        return FALSE;
    switch (g_CameraMode) {
    case CAMERAMODE_INTRO:
    case CAMERAMODE_FADESWIRL:
    case CAMERAMODE_SWIRL:
    case CAMERAMODE_POSEND:
        return TRUE;
    default:
        return FALSE;
    }
}

int coop_film_star(void) { return star; }

/* Both can skip the film. */
u16 coop_film_buttons(u16 buttons)
{
    int me = get_cur_playernum();

    return me == star ? buttons | joyGetButtons(!me, 0xFFFF) : 0;
}

/* ---- Before the mission ---- */

/* For each player, while the level loads. */
void coop_opening_film(void)
{
    static struct SetupIntroCamera *camera; /* the game only looks for one with the first player */

    if (get_cur_playernum() == 0)
        camera = ptr_random06cam_entry;
    ptr_random06cam_entry = camera;
    star = 0;
    bondviewSetCameraMode(coop_films && ptr_random06cam_entry && g_IntroSwirl ? CAMERAMODE_INTRO : CAMERAMODE_MP);
}

/* The bodies are there already, but the first picture is of the level only. */
bool coop_film_without_players(void)
{
    return coop_on && (g_CameraMode == CAMERAMODE_INTRO || g_CameraMode == CAMERAMODE_FADESWIRL);
}

/* The next part. The game does this for one player. */
void coop_film_goes_on(void)
{
    enum CAMERAMODE mode = g_CameraMode;

    if (!coop_film()) {
        bondviewAdvanceCameraMode();
        return;
    }
    for (int i = 0; i < COOP_PLAYERS; i++) {
        set_cur_player(i == 0 ? !star : star);
        g_CameraMode = mode;
        bondviewAdvanceCameraMode();
        g_CurrentPlayer->players_cur_animation = 0; /* afterwards the body has to start anew */
    }
    if (g_CameraMode == CAMERAMODE_SWIRL) {
        coord3d *lead = &g_playerPointers[star]->prop->pos, *other = &g_playerPointers[!star]->prop->pos;

        apart.x = other->x - lead->x;
        apart.y = other->y - lead->y;
        apart.z = other->z - lead->z;
        moment_count = 0;
        delay = DELAY;
    } else if (g_CameraMode == CAMERAMODE_FP) {
        g_CameraMode = CAMERAMODE_NONE; /* as in a mission that starts without a film */
        coop_players_start();
        for (int i = 0; i < COOP_PLAYERS; i++)
            g_playerPointers[i]->prop->chr->fadealpha = 255;
    }
}

/* ---- After the mission ---- */

static void arm(ChrRecord *chr, ITEM_IDS item)
{
    s32 prop = getPropForHeldItem(item);

    for (int hand = 0; hand < 2; hand++)
        if (chr->weapons_held[hand])
            objFreePermanently(chr->weapons_held[hand]->obj, 1);
    if (prop >= 0)
        something_with_generating_object(chr, prop, item, 0, NULL, NULL);
}

/* In place of the camera mode of the closing film, each time the script moves the camera. */
void coop_closing_film(void)
{
    int old = get_cur_playernum();
    bool begins = g_CameraMode != CAMERAMODE_POSEND;
    ITEM_IDS item;

    if (!coop_films) {
        coop_end_mission(); /* the screen is black already */
        return;
    }
    if (begins)
        star = MAX(coop_first_living(), 0);
    if (begins)
        coop_close_watches();
    item = g_playerPointers[star]->hands[GUNRIGHT].weaponnum;
    if (getPropForHeldItem(item) < 0 && !g_playerPointers[!star]->bonddead)
        item = g_playerPointers[!star]->hands[GUNRIGHT].weaponnum;
    for (int i = 0; begins && i < COOP_PLAYERS; i++) {
        ChrRecord *chr = g_playerPointers[i]->prop->chr;

        set_cur_player(i);
        currentPlayerStartChrFade(0.0f, 1.0f);
        chr->chrflags = CHRFLAG_INIT | (g_CurrentPlayer->bonddead ? CHRFLAG_HIDDEN : 0);
        chr->hidden = CHRHIDDEN_NONE;
        chr->aimendlshoulder = chr->aimendrshoulder = chr->aimendback = chr->aimendsideback = 0;
        chr->aimendcount = 1;
        chrlvMergeKneelToStand(chr, 0.0f);
        setsuboffset(chr->model, &g_CurrentPlayer->prop->pos);
        setsubroty(chr->model, bondviewGetPlayerYawRadians());
        arm(chr, item);
    }
    set_cur_player(star);
    bondviewSetCameraMode(CAMERAMODE_POSEND);
    set_cur_player(old);
    moment_count = 0;
    beside_known = FALSE;
    looks_on = bossGetStageNum() == LEVELID_CUBA;
    delay = bossGetStageNum() == LEVELID_DAM ? JUMP_DELAY : DELAY;
}

/* CHR_BOND_CINEMA in a script */
s32 coop_film_chrnum(s32 id)
{
    return coop_film() && !coop_film_without_players() ? g_playerPointers[star]->prop->chr->chrnum : id;
}

static coord3d next_to(const Moment *m, const coord3d *step)
{
    coord3d pos = m->pos;

    pos.x += -cosf(m->angle) * step->x + sinf(m->angle) * step->z;
    pos.z += sinf(m->angle) * step->x + cosf(m->angle) * step->z;
    return pos;
}

static void choose_place(const Moment *m)
{
    static const coord3d places[] = {{STEP, 0, 0}, {-STEP, 0, 0}, {STEP * 0.7f, 0, -STEP * 0.7f}, {-STEP * 0.7f, 0, -STEP * 0.7f}, {0, 0, -STEP}};

    static const coord3d far_places[] = {{-130, 0, -40}, {130, 0, -40}, {90, 0, -90}, {-90, 0, -90}, {0, 0, -130}};
    int first = 0;

    beside_known = TRUE;
    switch (bossGetStageNum()) {
    case LEVELID_DAM:     /* a narrow platform: in line, or one stands in the railing */
    case LEVELID_BUNKER1: /* a doorway */
        beside = places[4];
        return;
    case LEVELID_FACILITY: /* a conveyor belt: behind, but in view */
        beside = (coord3d){28, 0, -45};
        return;
    case LEVELID_FRIGATE: /* a small boat: next to the seat, not on it */
        beside = (coord3d){58, 0, -20};
        return;
    case LEVELID_ARCHIVES: /* Natalya is on the right */
    case LEVELID_DEPOT:    /* and here a guard, in the line of fire */
        first = 1;
        break;
    case LEVELID_SILO: /* a lift: not behind the door */
    case LEVELID_CONTROL:
    case LEVELID_CAVERNS:
        first = 2;
        break;
    }
    for (int n = 0; n < ARRAYCOUNT(places); n++) {
        int i = (first + n) % ARRAYCOUNT(places);
        coord3d pos = next_to(m, looks_on ? &far_places[i] : &places[i]);
        StandTile *tile = m->tile;

        beside = looks_on ? far_places[i] : places[i];
        if (stanTestLineUnobstructed(&tile, m->pos.x, m->pos.z, pos.x, pos.z, CDTYPE_OBJS | CDTYPE_DOORS, 0, 1, 0, 1))
            return;
    }
    beside = places[first];
}

/* The height of the hips is part of the moves. Not everybody is as tall. */
static void copy_moves(Model *model, const Moment *m, const Model *from)
{
    f32 size = model->scale / from->scale, move_size = model->anim_translation_scale;
    ModelRwData_HeaderRecord *root = &modelGetNodeRwData(model, model->obj->RootNode)->Header;

    memcpy(&model->anim, m->animation, sizeof(m->animation));
    model->anim_translation_scale = move_size;
    *root = m->root;
    root->unk24.y *= size;
    root->unk34.y *= size;
    root->unk40.y *= size;
    root->unk4c.y *= size;
}

/* The camera flies around the star, sometimes right through the other one. */
static void fade_near_camera(PropRecord *prop)
{
    f32 clear = (prop->zDepth - 50) / 50;

    prop->chr->fadealpha = clear >= 1 ? 255 : clear <= 0 ? 0 : (int)(clear * 255);
}

/* The star moves by itself. The other one gets the moves of the star. */
TICKOP coop_film_tick(PropRecord *prop)
{
    ChrRecord *chr = prop->chr, *lead = g_playerPointers[star]->prop->chr;
    Model *model = chr->model;
    s32 clock = g_ClockTimer;
    f32 delta = g_GlobalTimerDelta;
    TICKOP result;

    if (chr == lead) {
        Moment *m = &moments[moment_count++ % delay];

        result = chrTick(prop);
        memcpy(m->animation, &model->anim, sizeof(m->animation));
        getsuboffset(model, &m->pos);
        m->tile = prop->stan;
        m->angle = getsubroty(model);
        m->ground = chr->ground;
        m->manground = chr->manground;
        m->root = modelGetNodeRwData(model, model->obj->RootNode)->Header;
        m->flags = chr->chrflags;
        return result;
    }
    if (moment_count && looks_on) {
        const Moment *m = &moments[0];
        coord3d pos = prop->pos;

        if (!beside_known) {
            choose_place(m);
            pos = next_to(m, &beside);
            prop->stan = m->tile;
            stanTestLineUnobstructed(&prop->stan, m->pos.x, m->pos.z, pos.x, pos.z, 0, 0, 1, 0, 1);
            if (!prop->stan)
                prop->stan = m->tile;
            prop->pos = pos;
            setsuboffset(model, &pos);
            chr->chrflags |= CHRFLAG_INIT;
        }
        setsubroty(model, atan2f(lead->prop->pos.x - pos.x, lead->prop->pos.z - pos.z));
        return chrTick(prop);
    }
    if (moment_count) {
        /* The delay grows slowly, so that both stand still before the camera sees them. */
        int back = moment_count / 2 < delay ? moment_count / 2 : delay - 1;
        const Moment *m = &moments[(moment_count - 1 - back) % delay];
        const u32 same = CHRFLAG_HIDDEN | CHRFLAG_LOCK_Y_POS;
        coord3d pos, from = m->pos;

        if (g_CameraMode == CAMERAMODE_POSEND) {
            if (!beside_known)
                choose_place(m);
            pos = next_to(m, &beside);
            prop->stan = m->tile;
        } else {
            StandTile *tile = prop->stan;

            pos.x = m->pos.x + apart.x;
            pos.y = m->pos.y + apart.y;
            pos.z = m->pos.z + apart.z;
            if (!stanTestLineUnobstructed(&tile, prop->pos.x, prop->pos.z, pos.x, pos.z, CDTYPE_OBJS | CDTYPE_DOORS, 0, 1, 0, 1)) {
                pos.x = prop->pos.x; /* the mission starts here in a moment: not in a wall */
                pos.z = prop->pos.z;
            }
            from = prop->pos;
        }
        copy_moves(model, m, lead->model);
        stanTestLineUnobstructed(&prop->stan, from.x, from.z, pos.x, pos.z, 0, 0, 1, 0, 1);
        if (!prop->stan)
            prop->stan = m->tile;
        prop->pos = pos;
        setsuboffset(model, &pos);
        setsubroty(model, m->angle);
        if (!g_playerPointers[!star]->bonddead)
            chr->chrflags = (chr->chrflags & ~same) | (m->flags & same);
        chr->ground = m->flags & CHRFLAG_LOCK_Y_POS ? m->ground : stanGetPositionYValue(prop->stan, pos.x, pos.z);
        chr->manground = chr->ground + m->manground - m->ground;
        chr->sumground = chr->manground / GROUND_SMOOTH;
        for (int hand = 0; hand < 2; hand++)
            if (chr->weapons_held[hand] && !lead->weapons_held[hand])
                chrSetWeaponFlag4(chr, hand);
    }
    g_ClockTimer = 0;
    g_GlobalTimerDelta = 0;
    result = chrTick(prop);
    if (g_CameraMode == CAMERAMODE_SWIRL)
        fade_near_camera(prop);
    g_ClockTimer = clock;
    g_GlobalTimerDelta = delta;
    return result;
}
