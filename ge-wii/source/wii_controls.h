/*
 * wii_controls.h: what a Wii Remote can do and an N64 controller cannot. The game (bondview2.c
 * and front.c) and input.c share this description; hence only ordinary C types.
 */
#ifndef WII_CONTROLS_H
#define WII_CONTROLS_H

typedef struct {
    int pointing;           /* is pointing at the screen (or was a moment ago) */
    float x, y;             /* -1 to 1; y points down */
    int walk_x, walk_y;     /* -80 to 80 */
    int crouch, previous_weapon, detonate;
} WiiControls;

/* Gives 0 if this player does not use a Wii Remote. input.c */
_Bool input_wii_controls(int player, WiiControls *out);

/* game_glue.c: what state is the game in? */
_Bool game_in_menu(int player);
_Bool game_everyone_is_first(void);
int game_player_count(void);

#endif
