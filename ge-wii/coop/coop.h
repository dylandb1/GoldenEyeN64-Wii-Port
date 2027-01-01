/*
 * coop.h: two players in one mission. Only the co-op game (make coop) contains this.
 *
 * The game treats co-op as multiplayer for two: two views, two bodies, two sets of guns.
 * Where the rules of a mission count, it has to act as if one person plays; those places in the
 * game's own code use RULES_PLAYER_COUNT(), or COOP_ON with a function from here.
 */
#ifndef COOP_H
#define COOP_H

extern int coop_on; /* chosen in the menu */
#define COOP_ON coop_on

#define COOP_PLAYERS 2
#define COOP_MEMORY  "-ml0 -me0 -mgfx160 -mvtx120 -mt900 -ma450" /* kB; the Wii has room enough */

/* start and end of a mission */
void coop_start_position(coord3d *pos, StandTile **tile, f32 angle);
void coop_players_start(void); /* the players see the level again */
int coop_just_started(void);
s32 coop_control_style(void);
void coop_end_mission(void);
void coop_add_up_stats(void);

/* the films before and after a mission, coop_film.c */
extern bool coop_films;
bool coop_film(void); /* going on */
int coop_film_star(void);
u16 coop_film_buttons(u16 buttons);
void coop_opening_film(void);
bool coop_film_without_players(void);
void coop_film_goes_on(void);
void coop_closing_film(void);
s32 coop_film_chrnum(s32 id);
TICKOP coop_film_tick(PropRecord *prop);

/* players */
int coop_view_count(void);
void coop_order_players(PLAYER_ID *order);
int coop_first_living(void); /* -1: nobody */
bool coop_partner_lives(void);
void coop_player_is_out(void);
void coop_leave_items(void);
void coop_use_item(void);
void coop_hand_over_key(void);
u32 coop_mines_left_behind(void);
void coop_find_used_object(void);
bool coop_is_shown_player(PropRecord *prop);
bool coop_spares(s32 shooter); /* no harm done by your partner */
extern bool coop_moves_player; /* the players walk through each other */
s32 coop_civilians(void);
bool coop_holds_item(ITEM_IDS item);

/* Do something for both players. */
#define EACH_PLAYER(...) do { \
        if (coop_on) { \
            int old_player_ = get_cur_playernum(); \
            for (int player_ = 0; player_ < COOP_PLAYERS; player_++) { \
                set_cur_player(player_); \
                __VA_ARGS__; \
            } \
            set_cur_player(old_player_); \
        } else { \
            __VA_ARGS__; \
        } \
    } while (0)

/* At the start of a function that asks something about the current player: is it true for one of
 * the two? */
extern bool coop_asking;
#define COOP_ASK_BOTH(only_living, question) \
    if (coop_on && !coop_asking) { \
        int old_player_ = get_cur_playernum(); \
        bool yes_ = FALSE; \
        coop_asking = TRUE; \
        for (int player_ = 0; player_ < COOP_PLAYERS && !yes_; player_++) \
            if (!(only_living) || !g_playerPointers[player_]->bonddead) { \
                set_cur_player(player_); \
                yes_ = (question); \
            } \
        set_cur_player(old_player_); \
        coop_asking = FALSE; \
        return yes_; \
    }

/* guards */
extern bool coop_chr_has_turn;
void coop_action_tick(ChrRecord *chr);
TICKOP coop_chr_tick(PropRecord *prop);
bool coop_is_first_view(void);
void coop_fire(ChrRecord *chr, s32 hand);
s32 coop_gun_position(ChrRecord *chr, GUNHAND hand, coord3d *pos);
Mtxf *coop_last_view_matrix(void);
void coop_player_noticed(ChrRecord *chr);
void coop_player_hit(ChrRecord *chr);
bool coop_sees_other_player(ChrRecord *chr);
bool coop_room_seen(s32 room);
void coop_view_begins(void);
void coop_view_ends(void);
#define COOP_NOBODY 2 /* owner of what guards blow up */

/* cameras, drone guns, helicopters and trucks */
void coop_become(int player);
PropRecord *coop_next_living(PropRecord *previous);
PropRecord *coop_gun_target(AutogunRecord *gun);
void coop_vehicle_ai(void *vehicle, coord3d *pos);

/* tanks */
extern ALSoundState *coop_tank_sounds[4][2];
void coop_swap_tanks(int from, int to);
PropRecord *coop_tank_of(int player);
bool coop_someone_drives(void);
bool coop_tank_is_taken(PropRecord *tank);

/* choosing a character */
bool coop_meets(int body); /* walks around in the chosen mission already */
u8 *coop_met_name(const u8 *name);

/* the hand of your character, coop_hand.c */
void coop_dress_hand(ModelFileHeader *header);
struct texpool;
void coop_dress_skin(ModelFileHeader *header, struct texpool *pool);

/* scripts of a mission */
void coop_player_dies(void);
bool coop_mission_opens(void);
void coop_asks_room(ChrRecord *script, s32 pad);
bool coop_is_boat(s32 pad);
bool coop_back_in_boat(ChrRecord *script, s32 pad);
void coop_jump_begins(void);
bool coop_player_jumps(void);
bool coop_player_below(ChrRecord *script, f32 y);

/* the save */
void coop_choose_save(void);
void coop_other_save(void);
void coop_copy_folder(int from);
void coop_folders_changed(void);
void coop_folder_progress(int folder, LEVEL_SOLO_SEQUENCE *level, DIFFICULTY *difficulty);

/* texts and the watch */
extern bool coop_message_to_both;
void coop_add_message(const char *text);
const char *coop_next_message(void);
bool coop_message_waits(void);
void coop_take_watch(void);
bool coop_reads_watch(int player); /* nothing can happen to that player */
bool coop_all_read_watch(void);
void coop_close_watches(void);
Gfx *coop_watch_screen(Gfx *gdl, bool on);

#endif
