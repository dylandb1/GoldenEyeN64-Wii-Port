/* rdp.h: what the translator imitates of the N64's drawing chip (RDP). */
#ifndef RDP_H
#define RDP_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint8_t fmt, siz, palette;
    uint8_t cms, cmt, masks, maskt, shifts, shiftt;
    uint16_t line, tmem;          /* in steps of 8 bytes */
    uint16_t uls, ult, lrs, lrt;  /* in quarter texels */
} RdpTile;

/* Converts texels to GX coordinates: s * scale + offset. */
typedef struct {
    float scale_s, scale_t, offset_s, offset_t, half_s, half_t;
} RdpTexture;

extern RdpTile rdp_tiles[8];
extern uint32_t rdp_texture_misses;

void rdp_set_image(uint32_t w0, const void *data);
void rdp_set_tile(uint32_t w0, uint32_t w1);
void rdp_set_tile_size(uint32_t w0, uint32_t w1);
void rdp_load_block(uint32_t w0, uint32_t w1);
void rdp_load_tile(uint32_t w0, uint32_t w1);
void rdp_load_palette(uint32_t w0, uint32_t w1);
void rdp_forget_textures(void);
void rdp_begin_frame(void);
void rdp_bind_tile(int number, int map, int tlut, bool smooth, int smaller, RdpTexture *result);
void rdp_bind_closeness(int map, int least);

/* Turns the colour formula (G_SETCOMBINE) into TEV stages. */
typedef struct {
    bool texture0, texture1; /* does the formula use this texture? */
} RdpCombinerUse;

RdpCombinerUse rdp_combiner_use(uint32_t w0, uint32_t w1, bool two_cycles);
/* Gives the number of stages. closeness: the mix of the two textures comes from texture 2. */
int rdp_combiner_apply(uint32_t w0, uint32_t w1, bool two_cycles, bool closeness);

#endif
