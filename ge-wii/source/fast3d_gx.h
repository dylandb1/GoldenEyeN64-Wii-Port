#ifndef FAST3D_GX_H
#define FAST3D_GX_H

#include "n64_gbi.h"

typedef struct {
    uint32_t commands, vertices, triangles, rectangles, unknown, bad_addresses;
    uint32_t binds, flushes;
    uint64_t texture_ticks, mode_ticks;
    uint16_t seen[256]; /* how often each command occurred */
} Fast3dStats;

/* Runs an N64 display list and draws the result with GX. */
Fast3dStats fast3d_run(const Gfx *list);

#endif
