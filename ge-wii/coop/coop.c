/* coop.c: see coop.h. */
#include <ultra64.h>
#include <bondgame.h>
#include "game/player.h"
#include "game/front.h"
#include "game/stan.h"
#include "game/bg.h"
#include "game/bondview.h"
#include "game/bondinv.h"
#include "game/chrai.h"
#include "game/gun.h"
#include "game/chr.h"
#include "game/chraction.h"
#include "game/lv.h"
#include "game/mp_music.h"
#include "game/objective_status.h"
#include "game/textrelated.h"
#include <boss.h>
#include <joy.h>
#include <memp.h>
#include "game/file.h"
#include "game/file2.h"
#include <math.h>

void video_log(const char *format, ...);
int snprintf(char *text, size_t size, const char *format, ...);
size_t strcspn(const char *text, const char *stop);
void chrlvFireWeaponRelated(ChrRecord *chr, s32 hand);
f32 getsubroty(Model *model);
f32 atan2f(f32 x, f32 z);
bool alarmIsActive(void);
int bondinvHasInvItem(ITEM_IDS item);
void fileCheckSaveStageDifficultyTime(save_data *save, LEVEL_SOLO_SEQUENCE level, DIFFICULTY difficulty, s32 time);
void fileWriteSave(save_data *save);
void fileSetSaveFoldernum(save_data *save, u32 folder);
void fileOverwriteSaveSlotWithNewSave(save_data *old, save_data *save);
void fileSetSelectedBondTofolder(s32 folder, s32 bond);

int coop_on;
static void start_mission(void);

/* ---- Choosing a character ---- */

/* Nobody plays as somebody they will meet. The soldiers do not count: there are more of those. */
bool coop_meets(int body)
{
    static const struct { u8 level, body[4]; } met[] = {
        {LEVELID_FACILITY, {BODY_Trevelyan_Janus, BODY_Ourumov}},
        {LEVELID_BUNKER1,  {BODY_Boris}},
        {LEVELID_SILO,     {BODY_Ourumov}},
        {LEVELID_BUNKER2,  {BODY_Natalya_Skirt}},
        {LEVELID_STATUE,   {BODY_Trevelyan_Janus, BODY_Valentin_, BODY_Natalya_Skirt, BODY_Siberian_Guard_1_Mishkin}},
        {LEVELID_ARCHIVES, {BODY_Natalya_Skirt, BODY_Siberian_Guard_1_Mishkin}},
        {LEVELID_STREETS,  {BODY_Valentin_}},
        {LEVELID_TRAIN,    {BODY_Trevelyan_Janus, BODY_Ourumov, BODY_Natalya_Skirt, BODY_Xenia}},
        {LEVELID_JUNGLE,   {BODY_Natalya_Skirt, BODY_Xenia}},
        {LEVELID_CONTROL,  {BODY_Natalya_Skirt, BODY_Trevelyan_Janus, BODY_Boris}},
        {LEVELID_CAVERNS,  {BODY_Trevelyan_Janus}},
        {LEVELID_CRADLE,   {BODY_Trevelyan_Janus}},
        {LEVELID_AZTEC,    {BODY_Jaws}},
        {LEVELID_EGYPT,    {BODY_Baron_Samedi}},
    };

    for (int i = 0; i < ARRAYCOUNT(met); i++)
        for (int j = 0; j < 4 && met[i].body[j] && met[i].level == selected_stage; j++) /* 0 is a soldier */
            if (met[i].body[j] == body)
                return TRUE;
    return FALSE;
}

u8 *coop_met_name(const u8 *name)
{
    static char text[60];

    snprintf(text, sizeof(text), "%.*s is already in this mission\n", (int)strcspn((const char *)name, "\n"), (const char *)name);
    return (u8 *)text;
}

/* ---- Start of a mission ---- */

/* A mission has one starting place. The second player gets a free spot next to the first. */
void coop_start_position(coord3d *pos, StandTile **tile, f32 angle)
{
    const int cdtypes = CDTYPE_OBJS | CDTYPE_DOORS | CDTYPE_CHRS | CDTYPE_PATHBLOCKER;

    if (get_cur_playernum() == 0) {
        start_mission();
        coop_players_start();
        return;
    }
    f32 floor = stanGetPositionYValue(*tile, pos->x, pos->z);

    for (int step = 0; step < 6; step++) /* first on the same floor (the boat of Frigate), then anywhere */
        for (int i = 0; i < 8; i++) {
            int distance = 80 - step % 3 * 20;

            /* beside, then behind, then in front */
            static const int turns[8] = {2, 6, 3, 5, 4, 1, 7, 0};
            f32 direction = angle + turns[i] * (M_PI / 4);
            f32 x = pos->x + sinf(direction) * distance, z = pos->z + cosf(direction) * distance;
            StandTile *there = *tile;

            if (stanTestLineUnobstructed(&there, pos->x, pos->z, x, z, cdtypes, 0, 1, 0, 1) &&
                stanTestVolume(&there, x, z, 20, cdtypes, 0, 1) < 0 &&
                (step >= 3 || ABS(stanGetPositionYValue(there, x, z) - floor) < 40)) {
                pos->x = x;
                pos->z = z;
                *tile = there;
                return;
            }
        }
}

/* Below a low ceiling a player ducks. In the first pictures at once, or the view starts above that ceiling (the vent of Facility). */
static int fresh[COOP_PLAYERS];

void coop_players_start(void)
{
    for (int i = 0; i < COOP_PLAYERS; i++)
        fresh[i] = 6;
}

int coop_just_started(void)
{
    int *left = &fresh[get_cur_playernum() & 1];

    return COOP_ON && *left > 0 && (*left)-- > 0;
}

/*
 * The progress of one player and that of two are kept apart: the save memory has two parts (source/pi.c). The game
 * sees one of them at a time. The folders on the screen before the choice show the best of the two.
 */
extern int eeprom_part; /* source/pi.c */
extern u8 eeprom[2 * 512];
static bool folders_known;
static struct { LEVEL_SOLO_SEQUENCE level; DIFFICULTY difficulty; } best[MAX_FOLDER_COUNT];

static void use_save(int part)
{
    static const u32 nothing[8];
    u32 start[8];

    if (part == eeprom_part)
        return;
    eeprom_part = part;
    joyGamePakLongRead(0, (u8 *)start, sizeof(start));
    if (memcmp(start, nothing, sizeof(start)) == 0) /* never used: the same settings, but no missions yet */
        for (int i = SAVESLOT1; i < SAVESLOTRAMROM; i++) {
            memset(saves[i].times, 0, sizeof(saves[i].times));
            saves[i].unlocked_cheats_1 = saves[i].unlocked_cheats_2 = saves[i].unlocked_cheats_3 = 0;
            fileWriteSave(&saves[i]);
        }
    fileValidateSaves(); /* reads this part, and repairs what is wrong */
    folders_known = FALSE;
}

void coop_other_save(void) { use_save(!eeprom_part); }
void coop_choose_save(void) { use_save(coop_on ? 0 : 1); }
void coop_folders_changed(void) { folders_known = FALSE; }

/* The best that has been completed in a folder, by one player or by two. */
void coop_folder_progress(int folder, LEVEL_SOLO_SEQUENCE *level, DIFFICULTY *difficulty)
{
    if (!folders_known) {
        for (int i = 0; i < 2 * MAX_FOLDER_COUNT; i++) {
            int f = i % MAX_FOLDER_COUNT;
            LEVEL_SOLO_SEQUENCE l;
            DIFFICULTY d;

            fileGetHighestStageDifficultyCompletedForFolder(f, &l, &d);
            if (i < MAX_FOLDER_COUNT || d > best[f].difficulty || (d == best[f].difficulty && l > best[f].level)) {
                best[f].level = l;
                best[f].difficulty = d;
            }
            if (f == MAX_FOLDER_COUNT - 1)
                coop_other_save(); /* the second time: back to where we were */
        }
        folders_known = TRUE;
    }
    *level = best[folder].level;
    *difficulty = best[folder].difficulty;
}

static bool folder_is_empty(int folder)
{
    LEVEL_SOLO_SEQUENCE level;
    DIFFICULTY difficulty;

    coop_folder_progress(folder, &level, &difficulty);
    return level < SP_LEVEL_DAM;
}

/* Copies both parts of a folder to the first folder that is free in both. */
void coop_copy_folder(int from)
{
    int to = FOLDER1;

    if (folder_is_empty(from))
        return;
    while (to < MAX_FOLDER_COUNT && !folder_is_empty(to))
        to++;
    if (to >= MAX_FOLDER_COUNT)
        return;
    for (int i = 0; i < 2; i++) {
        save_data *old = fileGetSaveForFoldernum(from);

        if (old) {
            save_data copy = *old;

            fileSetSaveFoldernum(&copy, to);
            fileOverwriteSaveSlotWithNewSave(fileGetSaveForFoldernum(to), &copy);
        }
        coop_other_save(); /* the second time: back to where we were */
    }
    fileSetSelectedBondTofolder(to, fileGetBondForFolder(from));
}

/* Both players use the style of the save file. Styles with two controllers per player do not fit. */
s32 coop_control_style(void)
{
    save_data *save = fileGetSaveForFoldernum(selected_folder_num);
    s32 style = save ? (save->options & OPTION_CONTROLTYPE) >> 8 : CONTROLLER_CONFIG_HONEY;

    return style < CONTROLLER_CONFIG_PLENTY ? style : CONTROLLER_CONFIG_HONEY;
}

void coop_end_mission(void)
{
    bossReturnTitleStage();
}

/* The menu shows the numbers of the first player. */
void coop_add_up_stats(void)
{
    struct player_data *total = &g_playerPlayerData[0], *second = &g_playerPlayerData[1];

    for (int i = 0; i < 7; i++) {
        total->shot_count[i] += second->shot_count[i];
        second->shot_count[i] = 0;
    }
    total->kill_count += second->kill_count;
    total->killed_civilians += second->killed_civilians;
    second->kill_count = second->killed_civilians = 0;
}

s32 coop_civilians(void)
{
    return g_playerPlayerData[0].killed_civilians + g_playerPlayerData[1].killed_civilians;
}

/* ---- Players ---- */

static bool out[COOP_PLAYERS]; /* dead, and the picture has faded to black */
bool coop_asking, coop_moves_player;

static bool lives(int player)
{
    return g_playerPointers[player] && !g_playerPointers[player]->bonddead;
}

int coop_first_living(void)
{
    for (int i = 0; i < COOP_PLAYERS; i++)
        if (lives(i))
            return i;
    return -1;
}

bool coop_partner_lives(void) { return lives(!get_cur_playernum()); }

/* A film gets the whole screen, and so does whoever is left. */
static int only_view = -1; /* the player it is for; stays the same during a picture */

int coop_view_count(void) { return only_view >= 0 ? 1 : COOP_PLAYERS; }

/* Whoever dies leaves the things for the mission to the other: keys, gadgets, mines and explosives. */
extern void objDetach(PropRecord *prop);
extern void bondinvRemoveItem(InvItem *item);

/* The object becomes one of the current player, as if picked up. */
static void take_object(PropRecord *prop)
{
    if (prop->parent == g_playerPointers[!get_cur_playernum()]->prop) {
        objDetach(prop);
        chrpropReparent(prop, getCurrentPlayerProp());
    }
    bondinvAddPropToInv(prop);
}

static void take_ammo(struct player *from, struct player *to, ITEM_IDS weapon)
{
    s32 ammo = get_ammo_type_for_weapon(weapon);

    if (!ammo)
        return;
    to->ammoheldarr[ammo] += from->ammoheldarr[ammo];
    from->ammoheldarr[ammo] = 0;
    for (int hand = 0; hand < 2; hand++)
        if (from->hands[hand].weaponnum == weapon) {
            to->ammoheldarr[ammo] += from->hands[hand].weapon_ammo_in_magazine;
            from->hands[hand].weapon_ammo_in_magazine = 0;
        }
}

void coop_leave_items(void)
{
    struct player *from = g_CurrentPlayer, *to = g_playerPointers[!get_cur_playernum()];
    InvItem *first = from->ptr_inventory_first_in_cycle, *item = first;
    int me = get_cur_playernum();

    if (!item)
        return;
    set_cur_player(!me);
    coop_asking = TRUE; /* what this player has, not what the two have together */
    do {
        const char *text = NULL;

        if (item->type == INV_ITEM_PROP) {
            PropRecord *prop = item->type_inv_item.type_prop.prop;

            if (!bondinvHasPropInInv(prop)) {
                take_object(prop);
                text = (const char *)bondinvGetActivatedTextObject(prop->obj);
            }
        } else if (item->type == INV_ITEM_WEAPON) {
            ITEM_IDS weapon = item->type_inv_item.type_weap.weapon;
            bool mine = weapon >= ITEM_TIMEDMINE && weapon <= ITEM_TRIGGER;

            if (mine || weapon >= ITEM_BOMBCASE) {
                if (!bondinvHasInvItem(weapon)) {
                    bondinvAddInvItem(weapon);
                    text = (const char *)bondinvGetActivatedTextWeapon(weapon);
                }
                take_ammo(from, to, weapon);
            }
        }
        if (text)
            hudmsgBottomShow((char *)text);
        item = item->next;
    } while (item && item != first);
    coop_asking = FALSE;
    set_cur_player(me);

    /* gone here, or "leave it behind" can never be done: that asks whether one of the two still has it */
    for (int i = 0; i < from->equipmaxitems; i++)
        if (from->p_itemcur[i].type == INV_ITEM_PROP)
            bondinvRemoveItem(&from->p_itemcur[i]);
}

void coop_player_is_out(void)
{
    out[get_cur_playernum()] = TRUE;
    if (out[0] && out[1])
        bossRunTitleStage();
}

/* The game goes through the players in a random order. With one view, that player comes first. */
void coop_order_players(PLAYER_ID *order)
{
    int place[COOP_PLAYERS] = {0, 0};

    only_view = coop_film() ? coop_film_star() : out[0] != out[1] ? out[0] : -1;

    for (int i = 0; i < 4; i++)
        if (order[i] < COOP_PLAYERS)
            place[order[i]] = i;
    if (only_view >= 0 && place[only_view] > place[!only_view]) {
        PLAYER_ID swap = order[place[0]];

        order[place[0]] = order[place[1]];
        order[place[1]] = swap;
    }
}

bool coop_is_shown_player(PropRecord *prop)
{
    for (int i = 0; i < COOP_PLAYERS; i++)
        if (g_playerPointers[i]->prop == prop)
            return only_view < 0 || only_view == i;
    return FALSE;
}

bool coop_holds_item(ITEM_IDS item)
{
    for (int i = 0; i < COOP_PLAYERS; i++)
        if (lives(i) && (g_playerPointers[i]->hands[GUNRIGHT].weaponnum == item ||
                         g_playerPointers[i]->hands[GUNLEFT].weaponnum == item))
            return TRUE;
    return FALSE;
}

/*
 * A gadget such as the door decoder works on the nearest thing in view. The game looks for that before it draws, and
 * then the list of what is in view can still be that of the other player.
 */
static bool uses_item[COOP_PLAYERS];

void coop_use_item(void) { uses_item[get_cur_playernum()] = TRUE; }

void coop_find_used_object(void)
{
    if (coop_on && uses_item[get_cur_playernum()]) {
        PropRecord *prop = propFindForInteract();

        if (prop)
            prop->obj->state |= PROPSTATE_ACTIVATED;
        uses_item[get_cur_playernum()] = FALSE;
    }
}

/* The player with the analyzer takes the GoldenEye key from the other one, to copy it and then leave it behind. */
void coop_hand_over_key(void)
{
    WeaponObjRecord *key = NULL;
    int me = get_cur_playernum();

    if (!coop_on)
        return;
    coop_asking = TRUE;
    if (!bondinvHasGEKey()) {
        set_cur_player(!me);
        key = bondinvRemovePropWeaponByID(ITEM_GOLDENEYEKEY);
        bondinvRemoveItemByID(ITEM_GOLDENEYEKEY); /* it is there twice: as an object and as something to throw */
        set_cur_player(me);
        if (key) {
            take_object(key->prop);
            bondinvAddInvItem(ITEM_GOLDENEYEKEY);
            take_ammo(g_playerPointers[!me], g_playerPointers[me], ITEM_GOLDENEYEKEY); /* without it the key cannot be thrown */
        }
        if (g_playerPointers[!me]->hands[GUNRIGHT].weaponnum == ITEM_GOLDENEYEKEY) {
            set_cur_player(!me);
            currentPlayerEquipWeaponWrapper(GUNRIGHT, ITEM_UNARMED);
            set_cur_player(me);
        }
    }
    coop_asking = FALSE;
}

/* A detonator also sets off the remote mines of a player who has died; as bits, one for each player. */
u32 coop_mines_left_behind(void)
{
    u32 owners = 0;

    for (int i = 0; coop_on && i < COOP_PLAYERS; i++)
        if (!lives(i))
            owners |= 1 << i;
    return owners;
}

bool coop_spares(s32 shooter)
{
    return shooter >= 0 && shooter < COOP_PLAYERS && shooter != get_cur_playernum();
}

/* ---- Guards ---- */

/* For the code of the guards the current player is the one they are after. */

#define MAX_SLOTS 128
#define MAX_ROOMS 256
#define HOLD      300 /* so many 60ths of a second a guard stays with whoever drew its attention */

static struct { s8 target; s32 hold_until; bool seen[COOP_PLAYERS]; } guards[MAX_SLOTS];
static u8 rooms_seen[COOP_PLAYERS][MAX_ROOMS];
static int view_player, last_view;
bool coop_chr_has_turn;

static int slot_of(ChrRecord *chr)
{
    int slot = chr - g_ChrSlots;

    return slot >= 0 && slot < g_NumChrSlots && slot < MAX_SLOTS ? slot : -1;
}

static f32 distance_to(ChrRecord *chr, int player)
{
    coord3d *a = &chr->prop->pos, *b = &g_playerPointers[player]->prop->pos;
    f32 x = a->x - b->x, y = a->y - b->y, z = a->z - b->z;

    return x * x + y * y + z * z;
}

static int target_of(ChrRecord *chr)
{
    int slot = slot_of(chr), target, other;

    if (coop_first_living() < 0)
        return 0;
    if (slot < 0 || !chr->prop) /* the script of the mission itself */
        return coop_first_living();
    target = guards[slot].target;
    other = !target;
    if (!lives(target))
        target = other;
    else if (lives(other) && g_GlobalTimer >= guards[slot].hold_until &&
             distance_to(chr, other) < distance_to(chr, target) * 0.5f)
        target = other;
    return guards[slot].target = target;
}

static void set_target(ChrRecord *chr, int player)
{
    int slot = slot_of(chr);

    if (slot < 0 || !lives(player))
        return;
    guards[slot].target = player;
    guards[slot].hold_until = g_GlobalTimer + HOLD;
}

/* How hard guards hit depends on the health of the player. */
void coop_become(int player)
{
    set_cur_player(player);
    lvlSetMultipliersForDifficulty();
}

void coop_action_tick(ChrRecord *chr)
{
    int old = get_cur_playernum();

    coop_become(target_of(chr));
    coop_chr_has_turn = TRUE;
    chrlvActionTick(chr);
    coop_chr_has_turn = FALSE;
    coop_become(old);
}

/* A sound close by. A guard that is busy with someone stays with that player. */
void coop_player_noticed(ChrRecord *chr)
{
    int slot = slot_of(chr);

    if (slot >= 0 && g_GlobalTimer >= guards[slot].hold_until && !chrSawTargetRecently(chr))
        set_target(chr, get_cur_playernum());
}

void coop_player_hit(ChrRecord *chr) { set_target(chr, get_cur_playernum()); }

/* The guard does not see the player it is after. The other one, perhaps? */
bool coop_sees_other_player(ChrRecord *chr)
{
    static bool looking;
    int other = !get_cur_playernum();
    bool result;

    if (looking || !coop_chr_has_turn || !lives(other) || slot_of(chr) < 0)
        return FALSE;
    looking = TRUE;
    coop_become(other);
    result = chrCanSeeBond(chr);
    if (result)
        set_target(chr, other);
    else
        coop_become(!other);
    looking = FALSE;
    return result;
}

bool coop_is_first_view(void) { return get_player_position_in_shuffled(get_cur_playernum()) == 0; }

/* The game moves a guard while it draws a view. In the second view time stands still. */
TICKOP coop_chr_tick(PropRecord *prop)
{
    int slot = slot_of(prop->chr), me = get_cur_playernum();
    s32 clock = g_ClockTimer;
    f32 delta = g_GlobalTimerDelta;
    TICKOP result;

    if (!coop_is_first_view()) {
        g_ClockTimer = 0;
        g_GlobalTimerDelta = 0;
    } else if (slot >= 0 && (guards[slot].seen[0] || guards[slot].seen[1])) {
        prop->flags |= PROPFLAG_ONSCREEN; /* seen by someone in the last frame: no tricks now */
    }
    result = chrTick(prop);
    g_ClockTimer = clock;
    g_GlobalTimerDelta = delta;
    if (slot >= 0)
        guards[slot].seen[me] = result == TICKOP_NONE && (prop->flags & PROPFLAG_ONSCREEN);
    return result;
}

void coop_view_begins(void)
{
    int me = get_cur_playernum();

    for (int i = 0; i < g_MaxNumRooms && i < MAX_ROOMS; i++)
        rooms_seen[me][i] = getROOMID_isRendered(i);
}

void coop_view_ends(void) { last_view = get_cur_playernum(); }

bool coop_room_seen(s32 room)
{
    if (!coop_on || room < 0 || room >= MAX_ROOMS)
        return getROOMID_isRendered(room);
    return rooms_seen[0][room] || rooms_seen[1][room] || getROOMID_isRendered(room);
}

/* The matrices of a gun belong to the view in which it was drawn. */
Mtxf *coop_last_view_matrix(void)
{
    return coop_on ? g_playerPointers[last_view]->field_10EC : currentPlayerGetMatrix10EC();
}

void coop_fire(ChrRecord *chr, s32 hand)
{
    view_player = get_cur_playernum();
    coop_become(target_of(chr));
    chrlvFireWeaponRelated(chr, hand);
    coop_become(view_player);
}

s32 coop_gun_position(ChrRecord *chr, GUNHAND hand, coord3d *pos)
{
    int target = get_cur_playernum();
    s32 result;

    if (coop_on)
        set_cur_player(view_player);
    result = sub_GAME_7F02D630(chr, hand, pos);
    set_cur_player(target);
    return result;
}

/* ---- Cameras, drone guns, helicopters and trucks ---- */

/* The next player alive after this one (NULL: the first). With nobody left it is player 1. */
PropRecord *coop_next_living(PropRecord *previous)
{
    int next = coop_first_living();

    if (!previous)
        return g_playerPointers[next < 0 ? 0 : next]->prop;
    return previous == g_playerPointers[0]->prop && lives(1) ? g_playerPointers[1]->prop : NULL;
}

/* A drone gun aims at the closest player it can hit, or else at the closest one. */
PropRecord *coop_gun_target(AutogunRecord *gun)
{
    PropRecord *me = gun->prop, *best = NULL;
    f32 best_distance = 0;
    bool best_free = FALSE;

    for (PropRecord *player = coop_next_living(NULL); player; player = coop_next_living(player)) {
        f32 x = player->pos.x - gun->runtime_pos.x, z = player->pos.z - gun->runtime_pos.z;
        f32 distance = x * x + z * z, turn = atan2f(x, z) - gun->rot_related;
        StandTile *tile = me->stan;
        bool is_free;

        if (turn < -M_PI)
            turn += 2 * M_PI;
        else if (turn >= M_PI)
            turn -= 2 * M_PI;
        is_free = turn <= gun->unk88 && turn >= gun->unk8C && distance <= gun->aimdist * gun->aimdist;
        if (is_free) {
            bondviewUpdateGuardTankFlagsRelated(player, 0);
            is_free = stanTestLineUnobstructed(&tile, me->pos.x, me->pos.z, player->pos.x, player->pos.z,
                                               0x1B,
                                               me->pos.y, me->pos.y, player->pos.y, player->pos.y) && tile == player->stan;
            bondviewUpdateGuardTankFlagsRelated(player, 1);
        }
        if (!best || is_free > best_free || (is_free == best_free && distance < best_distance)) {
            best = player;
            best_distance = distance;
            best_free = is_free;
        }
    }
    return best;
}

/* The script of a helicopter or truck is about the closest player. */
void coop_vehicle_ai(void *vehicle, coord3d *pos)
{
    int old = get_cur_playernum(), closest = -1;
    f32 closest_distance = 0;

    for (int i = 0; i < COOP_PLAYERS; i++) {
        coord3d *there = &g_playerPointers[i]->prop->pos;
        f32 x = there->x - pos->x, z = there->z - pos->z, distance = x * x + z * z;

        if (lives(i) && (closest < 0 || distance < closest_distance)) {
            closest = i;
            closest_distance = distance;
        }
    }
    if (closest >= 0)
        set_cur_player(closest);
    ai(vehicle, PROP_TYPE_OBJ);
    set_cur_player(old);
}

/* ---- Tanks ---- */

/* The game remembers one set of facts about the player and the tank. Here each player has a set:
 * set_cur_player changes them over. */

extern f32 g_PlayerTankYOffset, g_TankTurnSpeed, g_TankOrientationAngle, g_TankTurretVerticalAngle,
    g_TankTurretVerticalAngleRelated, g_TankTurretOrientationAngleRad, g_TankTurretOrientationAngleDeg,
    tank_turret_turn_speed, g_TankTurretAngle, g_TankTurretTurn, g_TankEnteringSitHeight,
    g_TankEnteringSitHeightRemain, g_TankEnterBondHorizAngleDeg, g_TankEnterBondVertAngleDeg;
extern s32 g_PlayerIsInTank, g_BondCanEnterTank, g_ExplodeTankOnDeathFlag, g_TankDamagePenaltyTicks,
    g_TankEngineSfxVolume, g_EnterTankAudioState;
extern PropRecord *g_WorldTankProp, *g_PlayerTankProp;
extern coord3d g_TankModelPositionOffset, g_EnterTankCoord;

#define TANK_FACTS(X) \
    X(g_PlayerTankYOffset) X(g_TankTurnSpeed) X(g_TankOrientationAngle) X(g_TankTurretVerticalAngle) \
    X(g_TankTurretVerticalAngleRelated) X(g_TankTurretOrientationAngleRad) X(g_TankTurretOrientationAngleDeg) \
    X(tank_turret_turn_speed) X(g_TankTurretAngle) X(g_TankTurretTurn) X(g_TankEnteringSitHeight) \
    X(g_TankEnteringSitHeightRemain) X(g_TankEnterBondHorizAngleDeg) X(g_TankEnterBondVertAngleDeg) \
    X(g_PlayerIsInTank) X(g_BondCanEnterTank) X(g_ExplodeTankOnDeathFlag) X(g_TankDamagePenaltyTicks) \
    X(g_TankEngineSfxVolume) X(g_EnterTankAudioState) X(g_WorldTankProp) X(g_PlayerTankProp) \
    X(g_TankModelPositionOffset) X(g_EnterTankCoord)

#define DECLARE(name) typeof(name) name##_;
static struct { TANK_FACTS(DECLARE) } tanks[COOP_PLAYERS];
ALSoundState *coop_tank_sounds[4][2]; /* the sound player keeps the address, so these cannot move */

void coop_swap_tanks(int from, int to)
{
    if (!coop_on || from == to || from < 0 || from >= COOP_PLAYERS || to < 0 || to >= COOP_PLAYERS)
        return;
#define KEEP(name) tanks[from].name##_ = name;
#define TAKE(name) name = tanks[to].name##_;
    TANK_FACTS(KEEP)
    TANK_FACTS(TAKE)
}

static bool drives(int player)
{
    return player == get_cur_playernum() ? g_PlayerIsInTank : tanks[player].g_PlayerIsInTank_;
}

/* The tank in or on which this player is. */
PropRecord *coop_tank_of(int player)
{
    return player == get_cur_playernum() ? g_PlayerTankProp : tanks[player].g_PlayerTankProp_;
}

bool coop_someone_drives(void) { return drives(0) || drives(1); }

bool coop_tank_is_taken(PropRecord *tank)
{
    int other = !get_cur_playernum();

    return drives(other) && coop_tank_of(other) == tank;
}

/* ---- Death ---- */

/* The current player dies. Whatever the mission still needs goes to the other one. */
void coop_player_dies(void)
{
    int me = get_cur_playernum(), other = !me;

    if (g_PlayerIsInTank) {
        TankRecord *tank = (TankRecord *)g_PlayerTankProp->obj;

        tank->unkD8 = get_ammo_count_for_weapon(ITEM_TANKSHELLS) + get_ammo_in_hands_magazine(GUNRIGHT);
        tank->is_firing_tank = 0;
        add_ammo_to_weapon(ITEM_TANKSHELLS, 0);
        bondinvRemoveItemByID(ITEM_TANKSHELLS);
        g_PlayerIsInTank = 0;
    }
    if (!lives(other))
        return;
    for (ITEM_IDS item = ITEM_FIST + 1; item < ITEM_IDS_MAX; item++)
        if (bondinvHasInvItem(item)) {
            set_cur_player(other);
            bondinvAddInvItem(item);
            set_cur_player(me);
        }
    for (int i = 0; i < 30; i++) {
        int count = g_CurrentPlayer->ammoheldarr[i];

        if (count <= 0)
            continue;
        g_CurrentPlayer->ammoheldarr[i] = 0;
        set_cur_player(other);
        give_cur_player_ammo(i, g_CurrentPlayer->ammoheldarr[i] + count);
        set_cur_player(me);
    }
}

/* ---- Scripts of a mission ---- */

static struct { ChrRecord *script; s32 pad, time; } asked;
static bool left_boat[COOP_PLAYERS];
static int jumper;

/* Some scripts wait for the opening film. */
bool coop_mission_opens(void) { return g_CameraMode == CAMERAMODE_SWIRL || (!coop_films && g_GlobalTimer < 120); }

void coop_asks_room(ChrRecord *script, s32 pad)
{
    asked.script = script;
    asked.pad = pad;
    asked.time = g_GlobalTimer;
}

static bool in_room(ChrRecord *script, int player, s32 pad)
{
    int old = get_cur_playernum();
    bool result;

    set_cur_player(player);
    coop_asking = TRUE;
    result = check_if_actor_is_at_preset(script, pad);
    coop_asking = FALSE;
    set_cur_player(old);
    return result;
}

/* Is someone in the room this script just asked about? */
static bool in_asked_room(ChrRecord *script, int player)
{
    return asked.script != script || asked.time != g_GlobalTimer || in_room(script, player, asked.pad);
}

/*
 * Frigate starts and ends in the boat. Its script waits until Bond has left the boat, then until he is back.
 * Someone who has not been away yet does not count as back.
 */
#define BOAT 153
#define NEXT_TO_BOAT 149

bool coop_is_boat(s32 pad) { return bossGetStageNum() == LEVELID_FRIGATE && (pad == BOAT || pad == NEXT_TO_BOAT); }

bool coop_back_in_boat(ChrRecord *script, s32 pad)
{
    bool someone_left = FALSE, back = FALSE;

    for (int i = 0; i < COOP_PLAYERS; i++) {
        if (!lives(i))
            continue;
        if (!in_room(script, i, BOAT) && !in_room(script, i, NEXT_TO_BOAT))
            left_boat[i] = TRUE;
        someone_left |= left_boat[i];
        back |= left_boat[i] && in_room(script, i, pad);
    }
    return !someone_left || back;
}

/* Someone jumps off the dam: whoever is in the room this script asked about. */
void coop_jump_begins(void)
{
    coop_close_watches();
    jumper = 0;
    for (int i = COOP_PLAYERS - 1; i >= 0; i--)
        if (lives(i) && in_asked_room(asked.script, i))
            jumper = i;
}

bool coop_player_jumps(void) { return get_cur_playernum() == jumper; }

bool coop_player_below(ChrRecord *script, f32 y)
{
    if (script && slot_of(script) >= 0 && script->prop) /* a guard: about the player it is after */
        return getCurrentPlayerProp()->pos.y < y;
    for (int i = 0; i < COOP_PLAYERS; i++) {
        if (!lives(i) || g_playerPointers[i]->prop->pos.y >= y || !in_asked_room(script, i) || (jumper >= 0 && i != jumper))
            continue;
        if (bossGetStageNum() == LEVELID_CRADLE && lives(!i)) { /* a fall ends one life, not the mission */
            if (g_playerPointers[i]->prop->pos.y < -4000) {
                int old = get_cur_playernum();

                set_cur_player(i);
                bondviewKillCurrentPlayer();
                set_cur_player(old);
            }
            continue;
        }
        return TRUE;
    }
    return FALSE;
}

/* ---- Texts ---- */

#define QUEUE 5

static struct { char text[QUEUE][120]; int first, count; } messages[COOP_PLAYERS];
bool coop_message_to_both;

void coop_add_message(const char *text)
{
    for (int i = 0; i < COOP_PLAYERS; i++) {
        if (!coop_message_to_both && !coop_chr_has_turn && i != get_cur_playernum())
            continue;
        if (messages[i].count == QUEUE)
            continue;
        strncpy(messages[i].text[(messages[i].first + messages[i].count++) % QUEUE], text, sizeof(messages[i].text[0]) - 1);
    }
}

const char *coop_next_message(void)
{
    typeof(messages[0]) *m = &messages[get_cur_playernum()];
    const char *text = m->text[m->first];

    if (!m->count)
        return NULL;
    m->first = (m->first + 1) % QUEUE;
    m->count--;
    return text;
}

bool coop_message_waits(void) { return messages[get_cur_playernum()].count > 0; }

/* ---- The watch ---- */

/*
 * Everybody has a watch, in their own half of the screen. The mission goes on meanwhile, and nothing happens to the
 * one who reads. When nobody is left to play, the game stands still, as it does alone.
 */
void trigger_watch_zoom(f32 angle, f32 time), sub_GAME_7F05DAE4(GUNHAND hand), hudmsgsSetOn(s32 flags),
    gunSetSightVisible(s32 reason, bool visible), gunSetGunAmmoVisible(s32 reason, bool visible);
void viSetViewSize(s16 width, s16 height), viSetViewPosition(s16 left, s16 top);
extern u32 watch_screen_index, controller_options_index, game_options_index, controlstick_lr_enabled,
    watch_stick_y_nav_ready, watch_stick_y_prev_active;
extern s32 mission_brief_index, D_800409A4, watch_item_is_actively_selected, D_800409AC, watch_inventory_text_y,
    watch_inventory_text_target_y, g_curWatchItemIndex, watch_inventory_text_is_settled, D_800409C4, D_800409D0,
    D_800409D8;
extern f32 watch_inventory_cursor_pos, D_800409C8, D_800409CC, D_800409D4;

/* Where somebody is in the pages. The game has only one of these. */
static void *const page_state[] = {
    &watch_screen_index, &controller_options_index, &game_options_index, &controlstick_lr_enabled,
    &watch_stick_y_nav_ready, &watch_stick_y_prev_active, &mission_brief_index, &D_800409A4,
    &watch_item_is_actively_selected, &D_800409AC, &watch_inventory_text_y, &watch_inventory_text_target_y,
    &g_curWatchItemIndex, &watch_inventory_text_is_settled, &D_800409C4, &D_800409D0, &D_800409D8,
    &watch_inventory_cursor_pos, &D_800409C8, &D_800409CC, &D_800409D4};
static u32 pages[COOP_PLAYERS][ARRAYCOUNT(page_state)];
static int pages_of = -1;

/* From here on the pages are about the current player. */
void coop_take_watch(void)
{
    int me = get_cur_playernum();

    if (!coop_on || me == pages_of)
        return;
    for (int i = 0; i < ARRAYCOUNT(page_state); i++) {
        if (pages_of < 0)
            for (int player = 0; player < COOP_PLAYERS; player++)
                memcpy(&pages[player][i], page_state[i], 4);
        else
            memcpy(&pages[pages_of][i], page_state[i], 4);
        memcpy(page_state[i], &pages[me][i], 4);
    }
    pages_of = me;
}

bool coop_reads_watch(int player)
{
    s32 state = g_playerPointers[player]->watch_animation_state;

    return state != WATCH_ANIMATION_0x0 && state != WATCH_ANIMATION_0x1 && state != WATCH_ANIMATION_0xd;
}

bool coop_all_read_watch(void)
{
    for (int i = 0; i < COOP_PLAYERS; i++) {
        s32 state = g_playerPointers[i]->watch_animation_state;

        if (lives(i) && state != WATCH_ANIMATION_0x5 && state != WATCH_ANIMATION_0xc)
            return FALSE;
    }
    return TRUE;
}

/* Something happens that everybody has to see. */
void coop_close_watches(void)
{
    EACH_PLAYER(
        if (g_CurrentPlayer->watch_animation_state != WATCH_ANIMATION_0x0) {
            g_CurrentPlayer->watch_animation_state = WATCH_ANIMATION_0x0;
            g_CurrentPlayer->watch_pause_time = g_CurrentPlayer->timer_1C4 = 0;
            g_CurrentPlayer->pausing_flag = FALSE;
            g_CurrentPlayer->open_close_solo_watch_menu = FALSE;
            g_CurrentPlayer->step_in_view_watch_animation = 0;
            g_CurrentPlayer->pause_animation_counter = 0;
            g_CurrentPlayer->pause_state = 0;
            g_CurrentPlayer->vv_verta = 0;
            trigger_watch_zoom(60.0f, 1.0f);
            g_CurrentPlayer->zoomintime = 1.0f;
            g_CurrentPlayer->zoominfovy = 60.0f;
            sub_GAME_7F05DAE4(GUNLEFT);
            sub_GAME_7F05DAE4(GUNRIGHT);
            gunSetSightVisible(GUNAMMOREASON_DAMAGE, TRUE);
            gunSetGunAmmoVisible(GUNSIGHTREASON_NOCONTROL, TRUE);
            hudmsgsSetOn(1);
        });
    lvlSetControlsLockedFlag(FALSE);
}

/* Draws the pages in the half of the current player: see watch_half in fast3d_gx.c. */
Gfx *coop_watch_screen(Gfx *gdl, bool on)
{
    static s16 left, top, width, height;

    if (!coop_on || coop_view_count() == 1)
        return gdl;
    if (on) {
        left = viGetViewLeft();
        top = viGetViewTop();
        width = viGetViewWidth();
        height = viGetViewHeight();
        gDPPipeSync(gdl++);
        gDPSetCycleType(gdl++, G_CYC_FILL);
        gDPSetFillColor(gdl++, GPACK_RGBA5551(0, 0, 0, 1) << 16 | GPACK_RGBA5551(0, 0, 0, 1));
        gDPFillRectangle(gdl++, left, top, left + width - 1, top + height - 1);
        gDPPipeSync(gdl++);
        gDPSetCycleType(gdl++, G_CYC_1CYCLE);
        gDPNoOpTag(gdl++, 0x57415400 | (get_cur_playernum() + 1));
        viSetViewSize(viGetX(), viGetY());
        viSetViewPosition(0, 0);
    } else {
        gDPNoOpTag(gdl++, 0x57415400);
        viSetViewSize(width, height);
        viSetViewPosition(left, top);
    }
    gDPSetScissor(gdl++, G_SC_NON_INTERLACE, viGetViewLeft(), viGetViewTop(), viGetViewLeft() + viGetViewWidth(),
                  viGetViewTop() + viGetViewHeight());
    return gdl;
}

/* A new mission: forget the previous one. */
static void start_mission(void)
{
    memset(out, 0, sizeof(out));
    only_view = -1;
    memset(guards, 0, sizeof(guards));
    memset(rooms_seen, 0, sizeof(rooms_seen));
    memset(messages, 0, sizeof(messages));
    pages_of = -1;
    last_view = 0;
    memset(tanks, 0, sizeof(tanks));
    memset(coop_tank_sounds, 0, sizeof(coop_tank_sounds));
    memset(&asked, 0, sizeof(asked));
    memset(left_boat, 0, sizeof(left_boat));
    jumper = -1;
}

/* ---- Tests (source/test_script.h) ---- */

void change_player_pos_to_target(struct collision434 *col, coord3d *pos, StandTile *stan);

void coop_test_start(int difficulty, const int *characters, int films)
{
    coop_films = films;
    for (int i = 0; i < COOP_PLAYERS; i++)
        player_char[i] = characters[i]; /* of multiplayer, from 0 */
    coop_on = TRUE;
    lvlSetSelectedDifficulty(difficulty);
}

static void place(int number, coord3d *pos, StandTile *tile, f32 turn)
{
    struct player *p = g_playerPointers[number];
    f32 floor = bondviewYPositionRelated(tile, pos->x, pos->z);

    pos->y = floor + p->eyeheight;
    p->field_70 = p->stanHeight = floor;
    p->field_6C = floor / 0.17000002f;
    change_player_pos_to_target(&p->field_488, pos, tile);
    p->prop->pos = p->bondprevpos = *pos;
    p->prop->stan = tile;
    p->field_3B8.x = pos->x / 0.100000024f;
    p->field_3B8.y = pos->y / 0.100000024f;
    p->field_3B8.z = pos->z / 0.100000024f;
    p->vv_theta = turn;
    p->vv_verta = 0;
}

static ObjectRecord *find_object(int type, int number)
{
    for (PropRecord *prop = chrpropGetActiveTail(); prop; prop = prop->prev)
        if (prop->type == PROP_TYPE_OBJ && prop->obj->type == type && number-- == 0)
            return prop->obj;
    return NULL;
}

/* "do <frame> <what> <a> <b>" in a test script. */
void coop_test(const char *what, int a, int b)
{
    if (strcmp(what, "won") == 0) { /* mission a (from 0) has been completed on difficulty b */
        save_data *save = fileGetSaveForFoldernum(selected_folder_num); /* only in memory, not on the card */

        for (int difficulty = 0; save && difficulty <= b; difficulty++)
            fileCheckSaveStageDifficultyTime(save, a, difficulty, 100);
        return;
    }
    if (strcmp(what, "saves") == 0) { /* the save memory: first the part of two players, then that of one */
        for (int at = 0; at < (int)sizeof(eeprom); at += 32) {
            char line[65];

            for (int i = 0; i < 32; i++)
                sprintf(line + 2 * i, "%02x", eeprom[at + i]);
            video_log("saves %d: %s\n", at, line);
        }
        return;
    }
    if (strcmp(what, "films") == 0) { /* 0: none */
        coop_films = a;
        return;
    }
    if (strcmp(what, "paint") == 0) { /* a colour for every texture of the hand */
        extern int coop_hand_paint;
        coop_hand_paint = a;
        return;
    }
    if (strcmp(what, "weapon") == 0) { /* player a gets weapon b */
        extern void gunRequestHandWeaponChange(GUNHAND hand, s32 weapon, s32 now);
        int old = get_cur_playernum();

        set_cur_player(a);
        bondinvAddInvItem(b);
        give_cur_player_ammo(get_ammo_type_for_weapon(b), 200);
        gunRequestHandWeaponChange(GUNRIGHT, b, 1);
        set_cur_player(old);
        return;
    }
    if (!coop_on && (a != 0 || (strcmp(what, "object") && strcmp(what, "place") && strcmp(what, "ending") && strcmp(what, "done") && strcmp(what, "guards")))) { /* these also work for one player */
        video_log("coop test: %s ignored, this is not co-op\n", what);
        return;
    }

    int old = get_cur_playernum();

    video_log("coop test: %s %d %d\n", what, a, b);
    if (bossGetStageNum() == LEVELID_TITLE || !g_playerPointers[a & 1])
        return;
    set_cur_player(a & 1);
    if (strcmp(what, "place") == 0) { /* player a to place b of the level */
        PadRecord *pad = isNotBoundPad(b) ? &g_CurrentSetup.pads[b] : (PadRecord *)&g_CurrentSetup.boundpads[getBoundPadNum(b)];
        coord3d pos = pad->pos;

        place(a, &pos, pad->stan, 0);
    } else if (strcmp(what, "turn") == 0) { /* player a looks in direction b */
        g_playerPointers[a]->vv_theta = b;
    } else if (strcmp(what, "face") == 0) { /* player a looks at the other */
        coord3d *me = &g_playerPointers[a & 1]->prop->pos, *you = &g_playerPointers[~a & 1]->prop->pos;

        g_playerPointers[a & 1]->vv_theta = 180 - atan2f(me->x - you->x, me->z - you->z) * 180 / M_PI;
    } else if (strcmp(what, "guard") == 0) { /* player a in front of guard b, face to face */
        ChrRecord *chr = &g_ChrSlots[b];

        if (chr->model && chr->prop) {
            coord3d pos = chr->prop->pos;
            StandTile *tile = chr->prop->stan;
            f32 angle = getsubroty(chr->model);
            f32 x = pos.x + sinf(angle) * 250, z = pos.z + cosf(angle) * 250;

            if (stanTestLineUnobstructed(&tile, pos.x, pos.z, x, z, CDTYPE_OBJS | CDTYPE_DOORS, 0, 1, 0, 1)) {
                pos.x = x;
                pos.z = z;
                place(a, &pos, tile, 180 - angle * 180 / M_PI);
            } else {
                video_log("coop test: no room in front of guard %d\n", b);
            }
        }
    } else if (strcmp(what, "guards") == 0) { /* list of all guards */
        for (int i = 0; i < g_NumChrSlots; i++) {
            ChrRecord *chr = &g_ChrSlots[i];

            if (chr->model && chr->prop)
                video_log("guard %d (%d): body %d place %d %d %d room %d, action %d, after player %d, seen %d %d, damage %d\n", i, chr->chrnum, chr->bodynum,
                          (int)chr->prop->pos.x, (int)chr->prop->pos.y, (int)chr->prop->pos.z,
                          chr->prop->stan ? chr->prop->stan->room : -1, chr->actiontype, guards[i].target + 1,
                          guards[i].seen[0], guards[i].seen[1], (int)(chr->damage * 100));
        }
    } else if (strcmp(what, "bodies") == 0) { /* everybody a script can put in the level */
        for (AIListRecord *list = g_CurrentSetup.ailists; list && list->ailist; list++) {
            u8 *code = (u8 *)list->ailist;

            for (int at = 0; code[at] != AI_EndList; at += chraiitemsize(code, at))
                if (code[at] == AI_TRYSpawningChrAtPad || code[at] == AI_TRYSpawningChrNextToChr)
                    video_log("script %d: body %d place\n", (int)list->ID, code[at + 1]);
        }
    } else if (strcmp(what, "object") == 0 || strcmp(what, "tag") == 0) { /* player a in front of object b % 100 of type b / 100, or of what scripts call b */
        ObjectRecord *obj = what[0] == 't' ? objFindByTagId(b) : find_object(b / 100, b % 100);
        bool is_tank = obj && obj->type == PROPDEF_TANK;

        for (int i = 0; obj && i < 40; i++) { /* a tank: from any side, but not too close */
            int distance = is_tank ? 800 - i / 8 * 50 : 500 - i * 100;
            coord3d pos = obj->prop->pos;
            StandTile *tile = obj->prop->stan;
            f32 angle = is_tank ? i % 8 * (M_PI / 4) : obj->type == PROPDEF_AUTOGUN ? ((AutogunRecord *)obj)->rot_related : 0;

            if (obj->type == PROPDEF_CCTV) {
                struct CCTVRecord *camera = (struct CCTVRecord *)obj;
                angle = camera->unkC8 + camera->unkC4 + M_PI;
            }
            if (obj->type == PROPDEF_DOOR) { /* on one of its four sides */
                distance = i < 4 ? 130 : 0;
                angle = i * (M_PI / 2);
            }
            f32 x = pos.x + sinf(angle) * distance, z = pos.z + cosf(angle) * distance;

            if (distance <= 0 || stanTestLineUnobstructed(&tile, pos.x, pos.z, x, z, is_tank || obj->type == PROPDEF_DOOR ? 0 : CDTYPE_OBJS | CDTYPE_DOORS, 0, 1, 0, 1)) {
                pos.x = x;
                pos.z = z;
                place(a, &pos, tile, 180 - angle * 180 / M_PI);
                video_log("coop test: %d from the object\n", distance);
                break;
            }
        }
    } else if (strcmp(what, "doors") == 0) { /* list of the doors that scripts know, and how far they are open */
        for (int i = 0; i < 256; i++) {
            DoorRecord *door = (DoorRecord *)objFindByTagId(i);

            if (door && door->type == PROPDEF_DOOR)
                video_log("door %d: lock %x, open %d%%\n", i, (unsigned)door->keyflags, (int)(door->openPosition * 100));
        }
    } else if (strcmp(what, "scripts") == 0) { /* list of all scripts of the level, as bytes */
        for (AIListRecord *list = g_CurrentSetup.ailists; list && list->ailist; list++) {
            u8 *code = (u8 *)list->ailist;
            char line[200];
            int at = 0, size;

            do {
                size = chraiitemsize(code, at);
                int n = sprintf(line, "script %d:", (int)list->ID);
                for (int i = 0; i < size && i < 60; i++)
                    n += sprintf(line + n, " %02x", code[at + i]);
                video_log("%s\n", line);
                at += size;
            } while (code[at - size] != AI_EndList);
        }
    } else if (strcmp(what, "items") == 0 || strcmp(what, "inventory") == 0) { /* player a gets everything with a name of its own; a list of all it has */
        extern u16 *bondinvGetNameByIndex(s32 index);

        for (textoverride *text = what[1] == 't' ? g_playerPointers[1]->textoverrides : NULL; text; text = text->next)
            if (text->obj && text->obj->prop && text->weapon)
                bondinvAddPropToInv(text->obj->prop);
        for (int i = 0; i < bondinvCountTotalItemsInInv(); i++)
            video_log("item %d of player %d: %d %s", i, a + 1, (int)bondinvGetTextbyInvIndex(i), (char *)bondinvGetNameByIndex(i));
    } else if (strcmp(what, "key") == 0) { /* player a has the GoldenEye key */
        for (PropRecord *prop = chrpropGetActiveTail(); prop; prop = prop->prev)
            if (prop->type == PROP_TYPE_WEAPON && ((WeaponObjRecord *)prop->obj)->weaponnum == ITEM_GOLDENEYEKEY) {
                extern TICKOP propPickupByPlayer(PropRecord *prop, bool showstring);
                propExecuteTickOperation(prop, propPickupByPlayer(prop, TRUE));
                video_log("coop test: the key\n");
                break;
            }
    } else if (strcmp(what, "objectives") == 0) { /* how far each one is, as each player sees it */
        for (int i = 0; i < objectiveGetCount(); i++)
            video_log("objective %d: %d for player %d\n", i, get_status_of_objective(i), a + 1);
        for (int i = 0; b && i < objectiveGetCount(); i++)
            for (s32 *part = (s32 *)objective_ptrs[i]; (part[0] & 0xff) != PROPDEF_OBJECTIVE_END; part += sizepropdef((PropDefHeaderRecord *)part))
                video_log("objective %d: type %d, %d %d %d\n", i, (int)part[0] & 0xff, (int)part[1], (int)part[2], (int)part[3]);
    } else if (strcmp(what, "mines") == 0) { /* all things that were thrown */
        for (PropRecord *prop = chrpropGetActiveTail(); prop; prop = prop->prev)
            if (prop->type == PROP_TYPE_WEAPON && ((WeaponObjRecord *)prop->obj)->weaponnum >= ITEM_TIMEDMINE)
                video_log("thrown: %d, timer %d, owner %d\n", ((WeaponObjRecord *)prop->obj)->weaponnum, ((WeaponObjRecord *)prop->obj)->timer,
                          (int)((prop->obj->runtime_bitflags & RUNTIMEBITFLAG_OWNER) >> RUNTIMEBITSHIFT_OWNER) + 1);
    } else if (strcmp(what, "weak") == 0) { /* the next hit kills any guard */
        for (int i = 0; i < g_NumChrSlots; i++)
            if (g_ChrSlots[i].model && g_ChrSlots[i].prop)
                g_ChrSlots[i].damage = g_ChrSlots[i].maxdamage - 0.01f;
    } else if (strcmp(what, "gone") == 0) { /* take away guard b */
        chrFadeOut(&g_ChrSlots[b]);
    } else if (strcmp(what, "flag") == 0) { /* a script says that b has happened */
        chrSetStageFlags(NULL, b);
    } else if (strcmp(what, "used") == 0) { /* someone has used the object that scripts call b */
        objFindByTagId(b)->runtime_bitflags |= RUNTIMEBITFLAG_ACTIVATED;
    } else if (strcmp(what, "take") == 0) { /* player a has the object that scripts call b */
        bondinvAddPropToInv(objFindByTagId(b)->prop);
    } else if (strcmp(what, "hurt") == 0) { /* player a loses b percent of a full life */
        record_damage_kills(b / 100.0f, 0, 1, -1, 1);
    } else if (strcmp(what, "safe") == 0) { /* player a cannot be hurt (b = 1) */
        g_playerPointers[a]->cheatBondInvincible = b;
    } else if (strcmp(what, "ending") == 0) { /* the closing film: script b that has one */
        ChrRecord *chr;
        int runs = -1, any = b;

        if (b < 0 || b >= 0x400) /* below 0: the first script that ends with a black picture; from 0x400: the script with that number */
            b = 0;
        for (AIListRecord *list = g_CurrentSetup.ailists; list && list->ailist; list++) {
            u8 *code = (u8 *)list->ailist;
            int from = list->ID == any ? 0 : -1;

            if (list->ID >= 0x1000)
                runs++;
            for (int at = 0; code[at] != AI_EndList; at += chraiitemsize(code, at)) {
                if (code[at] == AI_BondDisableDamageAndPickups)
                    from = at;
                if ((code[at] == AI_CameraSwitch || code[at] == AI_CameraOrbitPad || (any < 0 && code[at] == AI_ScreenFadeToBlack)) && from >= 0 && (any < 0x400 || list->ID == any) && b-- == 0) {
                    video_log("coop test: script %d from %d\n", (int)list->ID, from);
                    chr = &g_ActiveChrs[list->ID >= 0x1000 ? runs : 0]; /* the one that runs this script already */
                    chr->ailist = (AIRecord *)list->ailist;
                    chr->aioffset = from;
                    chr->sleep = 0;
                    break;
                }
            }
        }
    } else if (strcmp(what, "done") == 0) { /* all objectives count as completed */
        extern s32 debug_all_obj_complete_flag;
        debug_all_obj_complete_flag = 1;
    }
    set_cur_player(old);
}

void coop_test_report(void)
{
    if (bossGetStageNum() == LEVELID_TITLE || !g_CurrentPlayer)
        return;
    video_log("alarm %d, in a tank: %d %d\n", (int)alarmIsActive(), drives(0), drives(1));
    for (int i = 0; i < 20; i++) {
        ObjectRecord *camera = find_object(PROPDEF_CCTV, i), *gun = find_object(PROPDEF_AUTOGUN, i);

        if (camera && ((struct CCTVRecord *)camera)->timer)
            video_log("camera %d has seen someone for %d\n", i, (int)((struct CCTVRecord *)camera)->timer);
        if (gun && ((AutogunRecord *)gun)->is_active)
            video_log("gun %d shoots at player %d\n", i, getPlayerPointerIndex(coop_gun_target((AutogunRecord *)gun)) + 1);
    }
    video_log("memory left: %d bytes, style %d\n", (int)mempGetBankSizeLeft(MEMPOOL_STAGE), (int)g_CurrentPlayer->cur_player_control_type_0);
    for (int i = 0; i < COOP_PLAYERS; i++) {
        struct player *p = g_playerPointers[i];

        PropRecord *tank = coop_tank_of(i);

        if (tank)
            video_log("player %d is %s a tank at %d %d %d, turn %d\n", i + 1, drives(i) ? "in" : "on", (int)tank->pos.x,
                      (int)tank->pos.y, (int)tank->pos.z, (int)(((TankRecord *)tank->obj)->tank_orientation_angle * 180 / M_PI));
        if (coop_film() && p && p->prop && p->prop->chr)
            video_log("film %d: body %d action %d, moves %x at %d speed %d, flags %x %x, camera %d fade %d\n", (int)g_CameraMode, i + 1, p->prop->chr->actiontype,
                      (int)p->bodyModel->anim, (int)p->bodyModel->animframe1, (int)(p->bodyModel->speed * 100),
                      (int)p->prop->chr->chrflags, (int)p->prop->chr->hidden, (int)p->cameramode, (int)p->prop->chr->fadealpha);
        if (p && p->prop)
            video_log("player %d: %d %d %d room %d, turn %d, health %d armour %d, dead %d, weapon %d with %d, shots %d, kills %d\n",
                      i + 1, (int)p->prop->pos.x, (int)p->prop->pos.y, (int)p->prop->pos.z, p->prop->stan ? p->prop->stan->room : -1,
                      (int)p->vv_theta, (int)(p->bondhealth * 100), (int)(p->bondarmour * 100), (int)p->bonddead,
                      (int)p->hands[GUNRIGHT].weaponnum, (int)p->hands[GUNRIGHT].weapon_ammo_in_magazine,
                      g_playerPlayerData[i].shot_count[0], g_playerPlayerData[i].kill_count);
    }
}
