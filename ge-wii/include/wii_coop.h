/*
 * wii_coop.h: the words in the code of the game that belong to co-op. Also used by tools/genprotos.sh,
 * which cannot compile the game without them.
 */
#ifndef WII_COOP_H
#define WII_COOP_H

/* The co-op game is a second program, built with COOP=1 from the same code. Everything of its
 * own is in the folder coop. In the normal game COOP_ON is 0, and the compiler leaves the
 * co-op lines out of the program. */
#ifdef COOP
#include "coop.h"
#else
#define COOP_ON 0
#endif
/* For mission rules: co-op has two players, but they play a mission for one. */
#define RULES_PLAYER_COUNT() (COOP_ON ? 1 : getPlayerCount())
#ifdef COOP
#define VIEW_COUNT() (COOP_ON ? coop_view_count() : getPlayerCount())
#else
#define VIEW_COUNT() getPlayerCount()
#define EACH_PLAYER(...) __VA_ARGS__
#define coop_room_seen(room) getROOMID_isRendered(room)
#endif

#endif
