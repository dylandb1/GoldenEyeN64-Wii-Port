/*
 * wii_prelude.h: is included automatically for every file of the game.
 *
 * The original code calls about 400 functions without declaring them. The compiler then
 * assumes that they return an integer, which goes wrong with floats.
 */
#ifndef WII_PRELUDE_H
#define WII_PRELUDE_H

#include <ultra64.h>
#include <assert.h>
#include <bondconstants.h>
#include <bondtypes.h>
#include "game/file.h"
#include "game/ob.h"
#include "sched.h"

/* Without these lines C sees a struct in a parameter list as a new type. */
struct Mtxf;
struct StanPrefixRecord;
struct bondstruct_unk_animation_related;
struct tex;
struct texpool;
struct textoverride;

#include "wii_protos.h"

void *memset(void *destination, int value, size_t size);
void chrObjRandomSetSeed(u32 seed); /* assembly on the N64 */
int memcmp(const void *a, const void *b, size_t size);

#include "wii_coop.h"

#endif
