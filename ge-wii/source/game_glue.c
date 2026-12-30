/*
 * game_glue.c: replaces game code that can only work on a real N64.
 * Is built with the game's own headers.
 */
#include <stdarg.h>
#include <stddef.h>
#include <ultra64.h>
#include <PR/os.h>
#include <bondgame.h>
#include "game/player.h"
#include "game/bondinv.h"
#include "game/gun.h"
#include "game/chrai.h"
#include "game/explosion.h"

#include "n64_os.h"
#include "wii_controls.h"

int vsnprintf(char *target, size_t size, const char *format, va_list args);
void video_log(const char *format, ...);
void input_rumble(int channel, _Bool on);

/* Is our description of the N64 structures right? If not, the build stops here. */
#define SAME(ours, theirs, a, b) \
    _Static_assert(__builtin_offsetof(ours, a) == __builtin_offsetof(theirs, b), #theirs "." #b)
SAME(N64MesgQueue, OSMesgQueue, valid_count, validCount);
SAME(N64MesgQueue, OSMesgQueue, first, first);
SAME(N64MesgQueue, OSMesgQueue, capacity, msgCount);
SAME(N64MesgQueue, OSMesgQueue, messages, msg);
SAME(N64Task, OSTask_t, type, type);
SAME(N64Task, OSTask_t, data_ptr, data_ptr);
SAME(N64Task, OSTask_t, data_size, data_size);
SAME(N64ContPad, OSContPad, stick_x, stick_x);
SAME(N64ContPad, OSContPad, error, errno);
SAME(N64ContStatus, OSContStatus, status, status);
_Static_assert(sizeof(N64MesgQueue) == sizeof(OSMesgQueue), "OSMesgQueue");
_Static_assert(sizeof(N64ContPad) == sizeof(OSContPad), "OSContPad");
_Static_assert(sizeof(N64ContStatus) == sizeof(OSContStatus), "OSContStatus");

/* The game reads two fields of Bond's model under another name (D336 of the PC port). */
#define IN_MODEL(field, model_field) \
    _Static_assert(__builtin_offsetof(struct player, field) == \
                   __builtin_offsetof(struct player, model) + __builtin_offsetof(Model, model_field), #field)
IN_MODEL(field_5C0, animframe1);
IN_MODEL(animFlipFlag, gunhand);

/* explosion.c sometimes looks at an object as a Scorch. */
_Static_assert(__builtin_offsetof(struct Scorch, model) == __builtin_offsetof(ObjectRecord, model) &&
               __builtin_offsetof(struct Scorch, unk02) == __builtin_offsetof(ObjectRecord, state), "Scorch");

/* ---- Work memory ---- */

/* The game divides up everything between the end of its code and this point. The N64 had about
 * 3 MB left. It has to stay below 0x81000000: above that an address looks like a segment. */
#define POOL_SIZE (8 * 1024 * 1024)
u8 game_memory[POOL_SIZE] __attribute__((aligned(16)));
__asm__(".globl _bssSegmentEnd\n.set _bssSegmentEnd, game_memory");

/* The N64 loaded game code in pieces (tlb_manage.c). Here everything is already in memory. */
void tlbmanageEstablishManagementTable(void) {}
void tlbmanageResetCurrentEntriesCount(void) {}
u8 *tlbmanageGetTlbAllocatedBlock(void) { return game_memory + POOL_SIZE; }

/* ---- Random numbers: random.s and chrObjRandom.s ---- */

u64 g_randomSeed = 0xAB8D9F7781280783ull;
u64 g_chrObjRandomSeed = 0xAB8D9F7781280783ull;

u32 randomGetNextFrom(u64 *seed)
{
    u64 s = *seed;
    u64 mixed = ((s & 1) << 32 | ((s >> 1) & 0xFFFFFFFF)) ^ ((s & 0xFFFFF) << 12);

    *seed = mixed ^ ((mixed >> 20) & 0xFFF);
    return (u32)*seed;
}

u32 randomGetNext(void) { return randomGetNextFrom(&g_randomSeed); }
u32 chrObjRandomGetNext(void) { return randomGetNextFrom(&g_chrObjRandomSeed); }
void randomSetSeed(u32 seed) { g_randomSeed = (s64)(s32)seed + 1; }
void chrObjRandomSetSeed(u32 seed) { g_chrObjRandomSeed = (s64)(s32)seed + 1; }

/* ---- Messages: rmon.c and crash.c ---- */

void osSyncPrintf(const char *format, ...)
{
    char line[256];
    va_list args;

    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    video_log("game: %s", line);
}

void rmonMain(void) {}
s32 rmonStatus(void) { return 0; }
s32 rmonGetToken(void) { return 1; } /* 1: no development system connected */
void crashInit(void) {}
void crashRenderFrame(u16 *buffer) {}
void crashSetMessage(char *message) { video_log("game: %s\n", message); }

/* ---- Rumble: motor.c ---- */

s32 osPfsInit(OSMesgQueue *queue, OSPfs *pfs, int channel) { return PFS_ERR_ID_FATAL; }
s32 osMotorInit(OSMesgQueue *queue, OSPfs *pfs, int channel) { pfs->channel = channel; return 0; }
s32 osMotorStart(OSPfs *pfs) { input_rumble(pfs->channel, 1); return 0; }
s32 osMotorStop(OSPfs *pfs) { input_rumble(pfs->channel, 0); return 0; }

/* Microcode for the N64's chips. Only the address is used, never the contents. */
u64 rspbootTextStart[1], rspbootTextEnd[1], gsp3DTextStart[1], gsp3DDataStart[1];
u64 aspMainTextStart[1], aspMainDataStart[1];

/* ---- For the controls: input.c ---- */

LEVELID bossGetStageNum(void);
extern MENU current_menu;
extern s32 g_stopPlayFlag;

_Bool game_in_menu(int player)
{
    struct player *p;

    if (bossGetStageNum() == LEVELID_TITLE || player < 0 || player >= 4)
        return 1;
    p = g_playerPointers[player];
    if (!p)
        return 1;
    if (getPlayerCount() > 1)
        return g_stopPlayFlag || p->mpmenuon;
    return p->watch_animation_state != WATCH_ANIMATION_0x0;
}

/* In the menu the number is not fixed yet. */
int game_player_count(void)
{
    return bossGetStageNum() == LEVELID_TITLE ? 4 : getPlayerCount();
}

/* Is there only one player? Styles 2.1 up to 2.4 use two controllers for that one player. */
_Bool game_everyone_is_first(void)
{
    if (bossGetStageNum() == LEVELID_TITLE)
        return current_menu < MENU_MP_CHAR_SELECT || current_menu > MENU_MP_TEAMS;
    return getPlayerCount() <= 1 &&
           (!g_playerPointers[0] || g_playerPointers[0]->cur_player_control_type_0 < CONTROLLER_CONFIG_PLENTY);
}

/* ---- Other ---- */

const float __libm_qnan_f = __builtin_nanf("");
void osCreatePiManager(OSPri priority, OSMesgQueue *queue, OSMesg *buffer, s32 count) {}
/* Talking to Rare's development system, which is not there. */
void osReadHost(void *buffer, u32 size) { video_log("game: osReadHost(%u)\n", size); }
void osWriteHost(void *buffer, u32 size) { video_log("game: osWriteHost(%u)\n", size); }

/* Where the player is, for the log of a test. */
void game_report_player(void)
{
    struct player *p = g_CurrentPlayer;

    if (!p || !p->prop)
        return;
    extern s32 g_GlobalTimer;

    video_log("player: clock %d, place %d %d %d, turn %d, speed %d/100 forward %d/100 sideways, magazine %d\n", (int)g_GlobalTimer,
              (int)p->prop->pos.x, (int)p->prop->pos.y, (int)p->prop->pos.z, (int)p->vv_theta,
              (int)(p->speedforwards * 100), (int)(p->speedsideways * 100),
              (int)p->hands[GUNRIGHT].weapon_ammo_in_magazine);
    video_log("look: up %d, cross %d %d, weapon %d, crouch %d, aim %d, watch %d, menu %d\n", (int)p->vv_verta,
              (int)p->crosshair_angle.x, (int)p->crosshair_angle.y, (int)getCurrentPlayerWeaponId(GUNRIGHT),
              (int)p->crouchpos, (int)p->insightaimmode, (int)p->watch_animation_state, game_in_menu(0));
}

void gunRequestHandWeaponChange(GUNHAND hand, s32 item, s32 animate);

/* Puts Bond on this level's tank; a test can then get in. */
extern PropRecord g_Props[];

static void go_to_tank(void)
{
    for (int i = 0; i < MAX_PROPS; i++) {
        PropRecord *prop = &g_Props[i];

        if (prop->type != PROP_TYPE_OBJ || !prop->obj || prop->obj->type != PROPDEF_TANK)
            continue;
        g_CurrentPlayer->field_488.collision_position = prop->pos;
        g_CurrentPlayer->field_488.current_tile_ptr = prop->stan;
        g_WorldTankProp = prop;
        video_log("test: to the tank\n");
        return;
    }
}

/* "tour": puts Bond on one of the level's fixed places, spread evenly over the whole list. */
void change_player_pos_to_target(struct collision434 *col, coord3d *pos, StandTile *stan);
f32 bondviewYPositionRelated(StandTile *stan, f32 x, f32 z);

void game_travel(int stop, int stops, int skip)
{
    struct player *p = g_CurrentPlayer;
    PadRecord *pads = g_CurrentSetup.pads, *pad;
    coord3d pos;
    f32 floor, angle;
    int count = 0;

    if (bossGetStageNum() == LEVELID_TITLE || !p || !p->prop || !pads)
        return;
    g_PlayerInvincible = 1;
    while (pads[count].plink)
        count++;
    if (count <= skip)
        return;
    pad = &pads[skip + stop * (count - skip) / stops];
    if (!pad->stan)
        return;
    floor = bondviewYPositionRelated(pad->stan, pad->pos.x, pad->pos.z);
    pos.x = pad->pos.x;
    pos.y = floor + p->eyeheight;
    pos.z = pad->pos.z;
    p->field_70 = p->stanHeight = floor;
    p->field_6C = floor / 0.17000002f;
    change_player_pos_to_target(&p->field_488, &pos, pad->stan);
    p->prop->pos = p->bondprevpos = pos;
    p->prop->stan = pad->stan;
    p->field_3B8.x = pos.x / 0.100000024f;
    p->field_3B8.y = pos.y / 0.100000024f;
    p->field_3B8.z = pos.z / 0.100000024f;
    angle = stop % 4 * 90.0f;
    p->vv_theta = angle;
    p->vv_verta = 0;
    video_log("tour: place %d of %d, room %d, %d %d %d\n", (int)(pad - pads), count, pad->stan->room,
              (int)pos.x, (int)pos.y, (int)pos.z);
}

/* "campaign": starts a mission from the menu, travels around, completes it and moves on to the next. */
#include "game/front.h"
extern s32 debug_all_obj_complete_flag, briefingpage, selected_stage;
extern DIFFICULTY selected_difficulty;
extern s32 stop_time_flag;

_Bool game_campaign_wants_start(void)
{
    return bossGetStageNum() == LEVELID_TITLE ? current_menu >= MENU_BRIEFING : stop_time_flag != 0;
}

void game_campaign(int level, int difficulty)
{
    static int begun, frames, last_stage, last_menu;
    int stage = bossGetStageNum();

    debug_all_obj_complete_flag = 1;
    frames = stage == last_stage && (int)current_menu == last_menu ? frames + 1 : 0;
    if (!frames)
        video_log("campaign: level %d, menu %d, command %d\n", stage, (int)current_menu, (int)briefingpage);
    last_stage = stage;
    last_menu = current_menu;
    if (stage == LEVELID_TITLE) {
        if (!begun && current_menu == MENU_MODE_SELECT && frames > 60) {
            for (int i = 0; mission_folder_setup_entries[i].folder_text_preset; i++)
                if (mission_folder_setup_entries[i].stage_id == level)
                    briefingpage = i;
            selected_stage = level;
            selected_difficulty = difficulty;
            frontChangeMenu(MENU_BRIEFING, FALSE);
            begun = 1;
        }
        return;
    }
    if (frames > 300 && frames < 600 && frames % 10 == 0)
        game_travel((frames - 300) / 10, 30, 0);
    if (frames > 760) /* as after the closing film: a press of a button ends the mission */
        stop_time_flag = stop_time_flag ? stop_time_flag : 1;
}

void game_give_weapon(int item)
{

    if (bossGetStageNum() == LEVELID_TITLE || !g_CurrentPlayer || !g_CurrentPlayer->prop)
        return;
    if (getPlayerCount() == 1)
        g_PlayerInvincible = 1;
    if (item == -2) /* crashes the game, to look at the crash screen */
        *(volatile int *)0xF0000001 = 1;
    if (item < 0) {
        go_to_tank();
        return;
    }
    bondinvAddInvItem(item);
    give_cur_player_ammo(get_ammo_type_for_weapon(item), 200);
    gunRequestHandWeaponChange(GUNRIGHT, item, 1);
    if (getPlayerCount() == 1 && item >= ITEM_WPPK && item <= ITEM_SHOTGUN) /* in both hands; that is only possible when playing alone */
        gunRequestHandWeaponChange(GUNLEFT, item % 2 ? item : ITEM_UNARMED, 1);
}
