/*
 * rdp_texture.c: the N64's texture memory (TMEM, 4 KB) and the translation to GX.
 *
 * The game keeps copying a piece of texture to that small memory and draws with it. At first we
 * only remember which copy was asked for. We keep converted textures, and the key is where a
 * texture came from plus a sample of its contents. Only when the key is new do we
 * really make the copy, with all the quirks of TMEM, and convert it for GX.
 */
#define Vtx OgcVtx
#include <gccore.h>
#undef Vtx
#include <malloc.h>
#include <string.h>

#include "rdp.h"
#include "wii_video.h"

#define TMEM_SIZE   4096
#define ARENA_SIZE  (12 * 1024 * 1024)
#define CACHE_SIZE  2048 /* power of 2 */
#define MAX_SIDE    1024

enum { FMT_RGBA, FMT_YUV, FMT_CI, FMT_IA, FMT_I };
enum { SIZ_4, SIZ_8, SIZ_16, SIZ_32 };
enum { CM_MIRROR = 1, CM_CLAMP = 2 };

typedef struct {
    uint32_t key[2];
    uint16_t width, height;
    GXTexObj object;
} CachedTexture;

/* A requested copy to TMEM. */
typedef struct {
    const uint8_t *data;
    uint16_t to, size;           /* place and size in TMEM, in bytes */
    uint16_t dxt, unit;          /* for a block: when the lines change over */
    uint16_t rows, row_size, stride; /* for a tile; rows is 0 for a block */
    uint32_t from;               /* bytes per line in main memory */
    uint32_t key[2];
} Load;

#define MAX_LOADS 32

static Load loads[MAX_LOADS];
static int load_count, loads_done; /* loads_done: this many are really in TMEM already */
static uint32_t frame_number = 1;
static uint32_t palette_key[2], bank_key[16][2]; /* per group of 16 colours */
static bool palette_changed;
static uint8_t tmem[TMEM_SIZE] __attribute__((aligned(32)));
static uint16_t palette[256];
static uint8_t *arena;
static uint32_t arena_used;
static CachedTexture *cache;
static int cache_count;
static struct { const uint8_t *data; int siz; uint32_t width; } image;

RdpTile rdp_tiles[8];
uint32_t rdp_texture_misses;

static void reset_cache(void)
{
    if (!arena) {
        arena = memalign(32, ARENA_SIZE);
        cache = memalign(32, CACHE_SIZE * sizeof(*cache));
        if (!arena || !cache) {
            SYS_Report("rdp: no memory for textures\n");
            for (;;)
                ;
        }
    }
    memset(cache, 0, CACHE_SIZE * sizeof(*cache));
    cache_count = 0;
    arena_used = 0;
    GX_InvalidateTexAll();
}

/* In a new level the same place may hold another texture. */
void rdp_forget_textures(void)
{
    video_finish();
    reset_cache();
}

/* From now on the contents of textures may be different. */
void rdp_begin_frame(void) { frame_number++; }

/* ---- Loading ---- */

void rdp_set_image(uint32_t w0, const void *data)
{
    image.data = data;
    image.siz = (w0 >> 19) & 3;
    image.width = (w0 & 0xFFF) + 1;
}

void rdp_set_tile(uint32_t w0, uint32_t w1)
{
    RdpTile *tile = &rdp_tiles[(w1 >> 24) & 7];

    tile->fmt = (w0 >> 21) & 7;
    tile->siz = (w0 >> 19) & 3;
    tile->line = (w0 >> 9) & 0x1FF;
    tile->tmem = w0 & 0x1FF;
    tile->palette = (w1 >> 20) & 15;
    tile->cmt = (w1 >> 18) & 3;
    tile->maskt = (w1 >> 14) & 15;
    tile->shiftt = (w1 >> 10) & 15;
    tile->cms = (w1 >> 8) & 3;
    tile->masks = (w1 >> 4) & 15;
    tile->shifts = w1 & 15;
}

void rdp_set_tile_size(uint32_t w0, uint32_t w1)
{
    RdpTile *tile = &rdp_tiles[(w1 >> 24) & 7];

    tile->uls = (w0 >> 12) & 0xFFF;
    tile->ult = w0 & 0xFFF;
    tile->lrs = (w1 >> 12) & 0xFFF;
    tile->lrt = w1 & 0xFFF;
}

/* Swaps the halves of each block of 2 x half bytes, the way TMEM stores odd lines. */
static void swap_halves(uint8_t *data, int size, int half)
{
    uint8_t keep[8];

    for (int i = 0; i + 2 * half <= size; i += 2 * half) {
        memcpy(keep, data + i, half);
        memcpy(data + i, data + i + half, half);
        memcpy(data + i + half, keep, half);
    }
}

static void hash(uint32_t key[2], const void *data, uint32_t bytes)
{
    const uint32_t *word = data;
    uint32_t a = key[0], b = key[1];

    for (uint32_t i = 0; i < bytes / 4; i++) {
        a = (a ^ word[i]) * 0x01000193;
        b = (b << 5 | b >> 27) + (a ^ word[i] >> 3);
    }
    key[0] = a;
    key[1] = b;
}

static void copy_to_tmem(const Load *load)
{
    if (load->rows) {
        for (int t = 0; t < load->rows; t++) {
            int to = load->to + t * load->stride;

            memcpy(tmem + to, load->data + t * load->from, load->row_size);
            if (t & 1)
                swap_halves(tmem + to, (load->row_size + 15) & ~15, load->unit / 2);
        }
        return;
    }
    memcpy(tmem + load->to, load->data, load->size);
    if (load->dxt)
        for (uint32_t i = 0, line = 0; i + load->unit <= load->size;
             i += load->unit, line += load->dxt * (load->unit / 8))
            if ((line >> 11) & 1)
                swap_halves(tmem + load->to + i, load->unit, load->unit / 2);
}

/* Carries out the remembered copies after all, in order. */
static void finish_loads(void)
{
    for (; loads_done < load_count; loads_done++)
        copy_to_tmem(&loads[loads_done]);
}

/*
 * A sample of the contents, for the key. Within a frame the contents do not change, so a
 * copy that was already asked for in this frame need not be read again.
 */
static void sample_load(Load *load, uint32_t bytes)
{
    static struct { uint32_t frame, shape[6], key[2]; } seen[256];
    uint32_t shape[6] = {(uint32_t)load->data, load->to << 16 | load->size, load->dxt << 16 | load->unit,
                         load->rows << 16 | load->row_size, load->stride, load->from};
    uint32_t slot = (shape[0] >> 3 ^ shape[0] >> 11 ^ shape[1]) & 255;
    uint32_t step = bytes <= 128 ? 4 : (bytes / 32) & ~3u;
    uint32_t sample[32];
    int samples = 0;

    if (seen[slot].frame != frame_number || memcmp(seen[slot].shape, shape, sizeof(shape)) != 0) {
        uint32_t key[2] = {0x811C9DC5, 0x12345678};

        for (uint32_t at = 0; at + 4 <= bytes && samples < 32; at += step)
            memcpy(&sample[samples++], load->data + at, 4);
        hash(key, shape, sizeof(shape));
        hash(key, sample, samples * 4);
        seen[slot].frame = frame_number;
        memcpy(seen[slot].shape, shape, sizeof(shape));
        memcpy(seen[slot].key, key, sizeof(key));
    }
    memcpy(load->key, seen[slot].key, sizeof(load->key));
}

static void remember_load(Load load)
{
    uint32_t bytes = load.rows ? (load.rows - 1) * load.from + load.row_size : load.size;
    int kept = 0, done = 0;

    /* Copies that are completely overwritten no longer matter. */
    for (int i = 0; i < load_count; i++) {
        if (loads[i].to >= load.to && loads[i].to + loads[i].size <= load.to + load.size)
            continue;
        if (i < loads_done)
            done++;
        loads[kept++] = loads[i];
    }
    load_count = kept;
    loads_done = done;
    if (load_count == MAX_LOADS) { /* does not occur; the oldest is dropped */
        finish_loads();
        memmove(loads, loads + 1, (MAX_LOADS - 1) * sizeof(*loads));
        load_count = loads_done = MAX_LOADS - 1;
    }

    sample_load(&load, bytes);
    loads[load_count++] = load;
}

void rdp_load_block(uint32_t w0, uint32_t w1)
{
    const RdpTile *tile = &rdp_tiles[(w1 >> 24) & 7];
    uint32_t uls = (w0 >> 12) & 0xFFF, ult = w0 & 0xFFF;
    uint32_t texels = ((w1 >> 12) & 0xFFF) + 1, dxt = w1 & 0xFFF;
    uint32_t to = tile->tmem * 8, size = ((texels << image.siz) + 1) >> 1;

    if (!image.data)
        return;
    size = (size + 7) & ~7u;
    if (to + size > TMEM_SIZE)
        size = TMEM_SIZE - to;
    remember_load((Load){
        .data = image.data + (((ult * image.width + uls) << image.siz) >> 1),
        .to = to, .size = size, .dxt = dxt, .unit = image.siz == SIZ_32 ? 16 : 8,
    });
    rdp_set_tile_size(w0, w1 & ~0xFFFu);
}

void rdp_load_tile(uint32_t w0, uint32_t w1)
{
    const RdpTile *tile = &rdp_tiles[(w1 >> 24) & 7];
    int uls = ((w0 >> 12) & 0xFFF) >> 2, ult = (w0 & 0xFFF) >> 2;
    int lrs = ((w1 >> 12) & 0xFFF) >> 2, lrt = (w1 & 0xFFF) >> 2;
    int size = (((lrs - uls + 1) << image.siz) + 1) >> 1, padded = (size + 7) & ~7;
    int stride = tile->line * (image.siz == SIZ_32 ? 16 : 8);
    int from = (image.width << image.siz) >> 1, to = tile->tmem * 8, rows = lrt - ult + 1;

    if (!image.data || size <= 0)
        return;
    if (stride > 0 && to + padded <= TMEM_SIZE && rows > (TMEM_SIZE - to - padded) / stride + 1)
        rows = (TMEM_SIZE - to - padded) / stride + 1;
    if (rows > 0 && to + padded <= TMEM_SIZE)
        remember_load((Load){
            .data = image.data + ult * from + ((uls << image.siz) >> 1),
            .to = to, .size = (rows - 1) * stride + padded, .unit = image.siz == SIZ_32 ? 16 : 8,
            .rows = rows, .row_size = size, .stride = stride, .from = from,
        });
    rdp_set_tile_size(w0, w1);
}

/* The key of a palette; calculated only once per frame, as with a texture. */
static void palette_load_key(uint32_t key[2], const uint16_t *source, int count)
{
    static struct { uint32_t frame; const uint16_t *source; int count; uint32_t key[2]; } seen[64];
    int slot = ((uint32_t)source >> 3 ^ (uint32_t)source >> 9) & 63;

    if (seen[slot].frame != frame_number || seen[slot].source != source || seen[slot].count != count) {
        seen[slot].frame = frame_number;
        seen[slot].source = source;
        seen[slot].count = count;
        seen[slot].key[0] = seen[slot].key[1] = 0;
        hash(seen[slot].key, source, count * 2);
    }
    memcpy(key, seen[slot].key, sizeof(seen[slot].key));
}

/* The game often puts the palette behind the texture; uls and ult then point to the place. */
void rdp_load_palette(uint32_t w0, uint32_t w1)
{
    const RdpTile *tile = &rdp_tiles[(w1 >> 24) & 7];
    int first = tile->tmem - 256;
    int uls = (w0 >> 14) & 0x3FF, ult = (w0 >> 2) & 0x3FF, lrs = (w1 >> 14) & 0x3FF;
    int from = (ult == 0x3FC ? 0 : ult * image.width) + uls; /* 0x3FC: variant without a place */

    const uint16_t *source;
    uint32_t key[2];
    int count;

    if (!image.data || first < 0)
        return;
    count = lrs - uls + 1;
    if (count > 256 - first)
        count = 256 - first;
    if (count <= 0)
        return;
    source = (const uint16_t *)image.data + from;
    memcpy(&palette[first], source, count * 2);
    if ((first | count) & 15) { /* part of a group: calculate the groups themselves */
        for (int bank = first / 16; bank <= (first + count - 1) / 16; bank++) {
            bank_key[bank][0] = bank_key[bank][1] = 0;
            hash(bank_key[bank], &palette[bank * 16], 32);
        }
    } else {
        palette_load_key(key, source, count);
        for (int bank = first / 16; bank < (first + count) / 16; bank++) {
            bank_key[bank][0] = key[0] + (bank - first / 16);
            bank_key[bank][1] = key[1];
        }
    }
    palette_changed = true;
}

/* ---- Converting ---- */

/* N64: 5 bits per colour and 1 bit alpha. GX: 5 bits if opaque, otherwise 4 bits and alpha. */
static inline uint16_t rgba16_to_gx(uint16_t c)
{
    if (c & 1)
        return 0x8000 | c >> 1;
    return (c >> 12) << 8 | ((c >> 7) & 15) << 4 | ((c >> 2) & 15);
}

static inline int wrap(int i, int mask, int mode)
{
    if (mask) {
        int flip = (mode & CM_MIRROR) && (i >> mask & 1);

        i &= (1 << mask) - 1;
        if (flip)
            i = (1 << mask) - 1 - i;
    }
    return i;
}

/* Works out how wide the texture becomes and how GX repeats it. */
static int side(int low, int high, int mask, int mode, uint8_t *gx_wrap)
{
    int size = ((high - low) >> 2) + 1;

    if (mask && !(mode & CM_CLAMP)) {
        *gx_wrap = mode & CM_MIRROR ? GX_MIRROR : GX_REPEAT;
        size = 1 << mask;
    } else {
        *gx_wrap = GX_CLAMP;
    }
    return size < 1 ? 1 : size > MAX_SIDE ? MAX_SIDE : size;
}

static void convert(uint8_t *out, const RdpTile *tile, int width, int height, int gx_format,
                    int tlut)
{
    int stride = tile->line * (tile->siz == SIZ_32 ? 16 : 8);
    int swap = tile->siz == SIZ_32 ? 8 : 4;
    int block_w = gx_format == GX_TF_I8 || gx_format == GX_TF_IA4 ? 8 : 4;
    bool ci = gx_format != GX_TF_RGBA8 && tlut;
    /* When repeating, GX does the mirroring; we then simply read one copy. */
    int modes = tile->cms & CM_CLAMP ? tile->cms : 0, modet = tile->cmt & CM_CLAMP ? tile->cmt : 0;

    for (int by = 0; by < height; by += 4) {
        for (int bx = 0; bx < width; bx += block_w) {
            for (int y = 0; y < 4; y++) {
                int t = wrap(by + y < height ? by + y : height - 1, tile->maskt, modet);
                int row = tile->tmem * 8 + t * stride, flip = t & 1 ? swap : 0;

                for (int x = 0; x < block_w; x++) {
                    int s = wrap(bx + x < width ? bx + x : width - 1, tile->masks, modes);
                    int at = (row + ((s << tile->siz) >> 1)) ^ flip;
                    int i = y * block_w + x, texel;

                    at &= TMEM_SIZE - 1;
                    texel = tmem[at];
                    if (tile->siz == SIZ_4)
                        texel = s & 1 ? texel & 15 : texel >> 4;
                    else if (tile->siz == SIZ_16)
                        texel = texel << 8 | tmem[at + 1];

                    if (ci) {
                        uint16_t c = palette[tile->siz == SIZ_4 ? tile->palette << 4 | texel
                                             : tile->siz == SIZ_16 ? texel >> 8 : texel];

                        ((uint16_t *)out)[i] = tlut == 3 ? (uint16_t)(c << 8 | c >> 8)
                                                         : rgba16_to_gx(c);
                    } else if (gx_format == GX_TF_RGBA8) {
                        out[i * 2] = tmem[at + 3];
                        out[i * 2 + 1] = tmem[at];
                        out[i * 2 + 32] = tmem[at + 1];
                        out[i * 2 + 33] = tmem[at + 2];
                    } else if (gx_format == GX_TF_RGB5A3) {
                        ((uint16_t *)out)[i] = rgba16_to_gx(texel);
                    } else if (gx_format == GX_TF_IA8) {
                        ((uint16_t *)out)[i] = texel << 8 | texel >> 8;
                    } else if (gx_format == GX_TF_IA4) {
                        if (tile->siz == SIZ_4) { /* 3 bits brightness, 1 bit alpha */
                            int light = texel >> 1;

                            out[i] = (texel & 1 ? 0xF0 : 0) | light << 1 | light >> 2;
                        } else {
                            out[i] = texel << 4 | texel >> 4;
                        }
                    } else {
                        out[i] = tile->siz == SIZ_4 ? texel * 17 : texel;
                    }
                }
            }
            out += gx_format == GX_TF_RGBA8 ? 64 : 32;
        }
    }
}

static int choose_format(const RdpTile *tile, int tlut)
{
    if (tile->siz == SIZ_32)
        return GX_TF_RGBA8;
    if (tlut) /* a 16 bit texel is then a place in the palette too: the upper byte (the sea) */
        return tlut == 3 ? GX_TF_IA8 : GX_TF_RGB5A3;
    if (tile->siz == SIZ_16)
        return tile->fmt == FMT_IA ? GX_TF_IA8 : GX_TF_RGB5A3;
    return tile->fmt == FMT_IA ? GX_TF_IA4 : GX_TF_I8;
}

/*
 * The tiles after this one may hold the same texture, each time half as large, for in the distance.
 * Gives how many of those GX can use; it only does this for sizes that are a power of 2.
 */
static int count_smaller(int number, int wanted, int width, int height)
{
    const RdpTile *tile = &rdp_tiles[number];
    int found = 0;
    uint8_t ignore;

    if ((width & (width - 1)) || (height & (height - 1)))
        return 0;
    while (found < wanted && number + found + 1 < 8 && (width > 1 || height > 1)) {
        const RdpTile *next = &tile[found + 1];

        width = width > 1 ? width >> 1 : 1;
        height = height > 1 ? height >> 1 : 1;
        if (next->fmt != tile->fmt || next->siz != tile->siz || next->palette != tile->palette ||
            next->tmem < tile[found].tmem ||
            side(next->uls, next->lrs, next->masks, next->cms, &ignore) != width ||
            side(next->ult, next->lrt, next->maskt, next->cmt, &ignore) != height)
            break;
        found++;
    }
    return found;
}

static int half_size(int size, int times) { return size >> times ? size >> times : 1; }

/*
 * Prepares this tile's texture at GX place map. tlut: 0 none, 2 RGBA16, 3 IA16.
 * smaller: at most this many of the next tiles hold the texture for in the distance.
 */
void rdp_bind_tile(int number, int map, int tlut, bool smooth, int smaller, RdpTexture *result)
{
    const RdpTile *tile = &rdp_tiles[number & 7];
    uint8_t wrap_s, wrap_t;
    int width = side(tile->uls, tile->lrs, tile->masks, tile->cms, &wrap_s);
    int height = side(tile->ult, tile->lrt, tile->maskt, tile->cmt, &wrap_t);
    int gx_format = choose_format(tile, tlut);
    int rows = tile->maskt && (1 << tile->maskt) < height ? 1 << tile->maskt : height;
    uint32_t begin = tile->tmem * 8;
    uint32_t used = rows * tile->line * (tile->siz == SIZ_32 ? 16 : 8);
    int levels = smaller ? count_smaller(number & 7, smaller, width, height) : 0;
    uint32_t key[2] = {0x811C9DC5, 0x12345678};
    uint32_t shape[4] = {
        width << 16 | height,
        (uint32_t)gx_format << 24 | tile->siz << 20 | tile->line << 8 | wrap_s << 4 | wrap_t,
        tile->masks << 12 | tile->maskt << 8 | tile->cms << 4 | tile->cmt,
        (uint32_t)levels << 16 | (uint32_t)tlut << 8 | tile->palette,
    };
    CachedTexture *entry;
    uint32_t slot;

    if (!arena)
        reset_cache();
    if (levels) { /* the last one has the highest place */
        const RdpTile *last = &tile[levels];
        int last_rows = half_size(height, levels);

        used = last->tmem * 8 - begin + last_rows * last->line * (tile->siz == SIZ_32 ? 16 : 8);
    }
    if (used > TMEM_SIZE - begin)
        used = TMEM_SIZE - begin;
    hash(key, shape, sizeof(shape));
    for (int i = 1; i <= levels; i++) {
        uint32_t place = tile[i].tmem << 16 | tile[i].line;

        hash(key, &place, sizeof(place));
    }
    for (int i = load_count - 1; i >= 0; i--) {
        if (loads[i].to < begin + used && loads[i].to + loads[i].size > begin)
            hash(key, loads[i].key, sizeof(loads[i].key));
        if (loads[i].to <= begin && loads[i].to + loads[i].size >= begin + used)
            break; /* what was underneath has been overwritten */
    }
    if (tlut && tile->siz == SIZ_4)
        hash(key, bank_key[tile->palette], sizeof(bank_key[0]));
    else if (tlut && tile->siz <= SIZ_16) {
        if (palette_changed) {
            palette_key[0] = palette_key[1] = 0;
            hash(palette_key, bank_key, sizeof(bank_key));
            palette_changed = false;
        }
        hash(key, palette_key, sizeof(palette_key));
    }

    for (slot = key[1] & (CACHE_SIZE - 1);; slot = (slot + 1) & (CACHE_SIZE - 1)) {
        entry = &cache[slot];
        if (!entry->width || (entry->key[0] == key[0] && entry->key[1] == key[1]))
            break;
    }
    if (!entry->width) {
        uint32_t size = 0;
        uint8_t *out;

        /* Not in one call: for smaller sizes GX leaves out the last one, and the next texture would then end up there. */
        for (int i = 0; i <= levels; i++)
            size += GX_GetTexBufferSize(half_size(width, i), half_size(height, i), gx_format, GX_FALSE, 0);

        if (arena_used + size > ARENA_SIZE || cache_count > CACHE_SIZE * 3 / 4) {
            video_finish(); /* GX may still be reading the old textures */
            reset_cache();
            entry = &cache[key[1] & (CACHE_SIZE - 1)];
        }
        out = arena + arena_used;
        arena_used += (size + 31) & ~31u;
        cache_count++;
        rdp_texture_misses++;
        finish_loads();
        for (int i = 0, at = 0; i <= levels; i++) {
            int w = half_size(width, i), h = half_size(height, i);

            convert(out + at, &tile[i], w, h, gx_format, tlut);
            at += GX_GetTexBufferSize(w, h, gx_format, GX_FALSE, 0);
        }
        DCFlushRange(out, size);
        entry->key[0] = key[0];
        entry->key[1] = key[1];
        entry->width = width;
        entry->height = height;
        GX_InitTexObj(&entry->object, out, width, height, gx_format, wrap_s, wrap_t, levels > 0);
        GX_InitTexObjLOD(&entry->object, GX_LINEAR, GX_LINEAR, 0, levels, 0, GX_FALSE, GX_FALSE, GX_ANISO_1);
    }
    GX_InitTexObjFilterMode(&entry->object, !smooth ? GX_NEAR : levels ? GX_LIN_MIP_LIN : GX_LINEAR,
                            smooth ? GX_LINEAR : GX_NEAR);
    GX_LoadTexObj(&entry->object, map);

    /* From texels to 0..1, including the tile's shift and starting point. */
    result->scale_s = (tile->shifts > 10 ? 1 << (16 - tile->shifts) : 1.0f / (1 << tile->shifts)) / width;
    result->scale_t = (tile->shiftt > 10 ? 1 << (16 - tile->shiftt) : 1.0f / (1 << tile->shiftt)) / height;
    result->offset_s = -(tile->uls * 0.25f) / width;
    result->offset_t = -(tile->ult * 0.25f) / height;
    result->half_s = 0.5f / width;
    result->half_t = 0.5f / height;
}

#define CLOSENESS_SIDE 16

/*
 * A texture that says how close a surface is: 1/16 for large texels up to 1 for texels of at most
 * one pixel. For that every smaller size holds the next value, and GX itself chooses the size.
 * least: the lowest value the game wants, in steps of 1/32.
 */
void rdp_bind_closeness(int map, int least)
{
    static uint8_t texels[32][32 * 12] __attribute__((aligned(32)));
    static GXTexObj objects[32];
    static bool ready[32];

    least &= 31;
    if (!ready[least]) {
        uint8_t *out = texels[least];

        for (int i = 0; i <= 4; i++) {
            uint32_t size = GX_GetTexBufferSize(CLOSENESS_SIDE >> i, CLOSENESS_SIDE >> i, GX_TF_I8, GX_FALSE, 0);
            int value = i ? (16 << i) - 1 : 8;

            memset(out, value < least * 8 ? least * 8 : value, size);
            out += size;
        }
        DCFlushRange(texels[least], sizeof(texels[least]));
        GX_InitTexObj(&objects[least], texels[least], CLOSENESS_SIDE, CLOSENESS_SIDE, GX_TF_I8, GX_REPEAT, GX_REPEAT, GX_TRUE);
        GX_InitTexObjLOD(&objects[least], GX_LIN_MIP_LIN, GX_LINEAR, 0, 4, 0, GX_FALSE, GX_FALSE, GX_ANISO_1);
        ready[least] = true;
    }
    GX_LoadTexObj(&objects[least], map);
}
