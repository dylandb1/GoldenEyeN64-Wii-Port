/*
 * fast3d_gx.c: reads an N64 display list and draws it with GX.
 *
 * On the N64 the RSP did this work: keeping track of matrices, transforming vertices and
 * passing on triangles. Here the Wii's processor does that, and GX draws.
 *
 * Matrices follow the N64: a point is a row, so point x matrix, and the
 * translation is in row 3.
 */
/* libogc has its own Vtx; rename that one, so the name stays free for the N64. */
#define Vtx OgcVtx
#include <gccore.h>
#undef Vtx
#include <ogc/lwp_watchdog.h>
#include <stdbool.h>
#include <string.h>

#include "test_script.h"
#include "fast3d_gx.h"

#include "ps_math.h"
#include "rdp.h"
#include "wii_video.h"

#define VERTEX_SLOTS 16 /* GoldenEye has 16 of them; G_TRI4 cannot handle more either */
#define MATRIX_STACK 10
#define DL_STACK     10
#define BATCH_VERTICES 384 /* 9 KB: fits in the fast 32 KB cache along with the rest */
#define MAX_LIGHTS   8
#define OUTSIDE_VIEW 15 /* the four sides of the screen */
#define TOO_CLOSE    16 /* in front of the near plane; GX clips there and the N64 does not */

typedef struct {
    float x, y, z, w;
    float s, t; /* in texels */
    uint8_t color[4];
    uint32_t outside; /* one bit for each side of the screen the point is outside of */
} ClipVertex; /* 32 bytes; ps_transform relies on this layout */

/* A vertex of the sky, x and y in N64 pixels. Same layout as in sky.c. */
typedef struct {
    float x, y, w, s, t;
    uint32_t color;
} ScreenVertex;

/* A vertex as it goes to GX. */
typedef struct {
    float x, y, z;
    uint32_t color;
    float s, t; /* in texels; GX converts this itself for each texture */
} OutVertex;

typedef struct {
    uint8_t color[3], pad0, color_copy[3], pad1;
    int8_t direction[3];
    uint8_t pad2;
} N64Light;

typedef struct {
    int16_t scale[4], translate[4]; /* in quarter pixels */
} N64Viewport;

static struct {
    float projection[4][4];
    float modelview[MATRIX_STACK][4][4];
    int modelview_top;
    float combined[4][4]; /* modelview x projection */
    bool combined_dirty;
    ClipVertex vertices[VERTEX_SLOTS] __attribute__((aligned(32)));
    uint32_t geometry_mode;
    N64Viewport viewport;
    float texture_scale[2];
    int texture_tile, texture_levels; /* levels: this many smaller sizes for in the distance */
    bool texture_on;
    N64Light lights[MAX_LIGHTS + 1]; /* the last one is the ambient light */
    int light_count;
    int8_t look_at[2][3];
    float light_dirs[MAX_LIGHTS][3], light_colors[MAX_LIGHTS][3], look_dirs[2][3];
    bool lights_dirty;
    float fog_scale, fog_offset;
} rsp;

static struct {
    uint32_t mode_h, mode_l;
    uint32_t combine_w0, combine_w1;
    uint32_t primitive, environment, fog, blend, fill;
    uint8_t prim_lod, least_lod;
    uint32_t color_image, depth_image;
    int screen_width;
    uint32_t scissor_w0, scissor_w1;
} rdp;

/* What has to go to GX again before we draw on. */
enum {
    DIRTY_MODE = 1,       /* colour formula, blending, depth */
    DIRTY_COLORS = 2,
    DIRTY_TEXTURE = 4,
    DIRTY_PROJECTION = 8, /* the viewport as well */
    DIRTY_SCISSOR = 16,
    DIRTY_ALL = 31
};
static unsigned dirty;

/* How GX is set up now. */
static struct {
    bool rect;        /* rectangles in pixels instead of triangles */
    bool perspective;
    int tile;
    bool use[2];
    bool detail;
    RdpTexture texture[2];
} gx;

float fast_sqrtf(float value); /* fast_math.c */

static Fast3dStats stats;
static uint32_t segments[16];

/*
 * Addresses in a display list come in three kinds: ordinary (0x80...), physical (the address
 * without that 0x80) and with a segment number in bits 24-27, which refers to a base address.
 * Gives NULL if it is not memory, so that a wrong list does not crash the game.
 */
static const void *resolve(uint32_t address)
{
    if (address < 0x10000000) {
        address = segments[address >> 24] + (address & 0xFFFFFF);
        if (address < 0x10000000)
            address |= 0x80000000;
    }
    if ((address >= 0x80000000 && address < 0x81800000) ||
        (address >= 0x90000000 && address < 0x94000000))
        return (const void *)address;
    if (stats.bad_addresses++ == 0)
        SYS_Report("fast3d: unknown address %08x\n", (unsigned)address);
    return NULL;
}

static OutVertex batch[BATCH_VERTICES] __attribute__((aligned(32)));
static int batch_count;

/*
 * Sets GX up to take over our already transformed points.
 *
 * The N64 delivers (x, y, z, w), but GX only accepts (x, y, z) and makes
 * w = -z itself. So with perspective we pass -w as z. The real depth is always
 * z = scale * w + offset, so GX can work it back out from that. GX expects depth
 * from -w to 0 where the N64 uses -w to w, hence the halving.
 */
static void load_projection(void)
{
    const float (*p)[4] = (const float (*)[4])rsp.projection;
    float length = p[0][3] * p[0][3] + p[1][3] * p[1][3] + p[2][3] * p[2][3];
    Mtx44 m;

    memset(m, 0, sizeof(m));
    m[0][0] = m[1][1] = 1.0f;
    gx.perspective = !gx.rect && length > 1e-9f;
    if (gx.perspective) {
        float scale = (p[0][2] * p[0][3] + p[1][2] * p[1][3] + p[2][2] * p[2][3]) / length;
        float offset = p[3][2] - scale * p[3][3];

        m[2][2] = (1.0f - scale) * 0.5f;
        m[2][3] = offset * 0.5f;
        m[3][2] = -1.0f;
        GX_LoadProjectionMtx(m, GX_PERSPECTIVE);
    } else {
        m[2][2] = 0.5f;
        m[2][3] = -0.5f;
        m[3][3] = 1.0f;
        GX_LoadProjectionMtx(m, GX_ORTHOGRAPHIC);
    }
}

/* From N64 pixels to those of the Wii. The N64 draws 320x240 or 440x330. */
static float screen_scale_x(void) { return (float)video_width() / rdp.screen_width; }
static float screen_scale_y(void) { return video_height() / (rdp.screen_width * 0.75f); }

#ifdef COOP
/*
 * The pages of the watch are made for a whole screen. With two players the game sets watch_half to 1 or 2
 * (coop_watch_screen), and then all of it is drawn smaller, in the upper or the lower half. What is above and below
 * the page falls off.
 */
#define WATCH_SIZE 0.66f
static int watch_half;

static float to_half_x(float x) { return video_width() * 0.5f + (x - video_width() * 0.5f) * WATCH_SIZE; }
static float to_half_y(float y)
{
    return video_height() * (watch_half * 0.5f - 0.25f) + (y - video_height() * 0.5f) * WATCH_SIZE;
}
#endif

static void load_viewport(void)
{
    float x = 0, y = 0, width = video_width(), height = video_height();
    /* Bring decals on a wall slightly forward, otherwise they flicker. The rest therefore starts
     * slightly further away, so that the lead is just as large right in front of the camera. */
    float near = (rdp.mode_l & ZMODE_MASK) == ZMODE_DECAL ? 0.0f : 0.0002f;

    if (!gx.rect && rsp.viewport.scale[0]) {
        const N64Viewport *v = &rsp.viewport;
        float sx = screen_scale_x() * 0.25f, sy = screen_scale_y() * 0.25f;

        x = (v->translate[0] - v->scale[0]) * sx;
        y = (v->translate[1] - v->scale[1]) * sy;
        width = 2 * v->scale[0] * sx;
        height = 2 * v->scale[1] * sy;
    }
#ifdef COOP
    if (watch_half) { /* the whole screen, in the half of one player */
        x = to_half_x(0);
        y = to_half_y(0);
        width = to_half_x(video_width()) - x;
        height = to_half_y(video_height()) - y;
    }
#endif
    GX_SetViewport(x, y, width, height, near, near + 0.9998f);
}

static void load_scissor(void)
{
    float sx = screen_scale_x() * 0.25f, sy = screen_scale_y() * 0.25f;
    int first = (rdp.scissor_w0 >> 12) & 0xFFF, last = (rdp.scissor_w1 >> 12) & 0xFFF;
    int left, right, top = (rdp.scissor_w0 & 0xFFF) * sy, bottom = (rdp.scissor_w1 & 0xFFF) * sy;

    /* The game leaves a pixel open on the left and right. An old TV hid that, screens now do not. */
    left = first <= 4 ? 0 : first * sx;
    right = last >= (rdp.screen_width - 1) * 4 ? video_width() : last * sx;

#ifdef COOP
    if (watch_half) {
        int half_top = (watch_half - 1) * video_height() / 2, half_bottom = watch_half * video_height() / 2;

        left = to_half_x(left);
        right = to_half_x(right);
        top = to_half_y(top);
        bottom = to_half_y(bottom);
        if (top < half_top)
            top = half_top;
        if (bottom > half_bottom)
            bottom = half_bottom;
    }
#endif
    if (right > video_width())
        right = video_width();
    if (bottom > video_height())
        bottom = video_height();
    if (right > left && bottom > top)
        GX_SetScissor(left, top, right - left, bottom - top);
}

static GXColor to_gx_color(uint32_t c)
{
    return (GXColor){c >> 24, c >> 16, c >> 8, c};
}

static void load_colors(void)
{
    /* With mipmaps GX mixes the sizes itself, so the formula always gets the first one (0). */
    GXColor lod = {0, rdp.prim_lod, 0, 0};
    uint32_t amount;

    GX_SetTevColor(GX_TEVREG0, to_gx_color(rdp.primitive));
    GX_SetTevColor(GX_TEVREG1, to_gx_color(rdp.environment));
    GX_SetTevKColor(GX_KCOLOR0, lod);
    GX_SetTevKColor(GX_KCOLOR1, to_gx_color(rdp.fog));
    amount = rdp.fog & 0xFF;
    GX_SetTevKColor(GX_KCOLOR2, (GXColor){(rdp.fog >> 24) * amount / 255, (rdp.fog >> 16 & 0xFF) * amount / 255,
                                          (rdp.fog >> 8 & 0xFF) * amount / 255, 255});
}

static int cycle_type(void) { return (rdp.mode_h >> 20) & 3; }

static bool fog_active(void)
{
    /* First blend: fog colour (3) times the alpha of the vertex (2). */
    return cycle_type() == CYCLE_2 && (rdp.mode_l >> 30) == 3 && ((rdp.mode_l >> 26) & 3) == 2;
}

/* The other kind: one amount for the whole object, the alpha of the fog colour itself. The game
 * uses it for people and loose objects, both for the fog and for the shadow of the room. */
static bool even_fog_active(void)
{
    return cycle_type() == CYCLE_2 && (rdp.mode_l >> 30) == 3 && ((rdp.mode_l >> 26) & 3) == 1 &&
           (rdp.fog & 0xFF);
}

/* A photo that fades to the fog colour at its edges: Bond's portrait in the folder. */
static bool edge_fade_active(void)
{
    return cycle_type() == CYCLE_2 && (rdp.mode_l >> 30) == 0 && ((rdp.mode_l >> 26) & 3) == 2 &&
           ((rdp.mode_l >> 22) & 3) == 3;
}

/* Does the game let the drawing chip choose between sizes of a texture? */
static bool sizes_active(void) { return cycle_type() == CYCLE_2 && (rdp.mode_h >> 16 & 1) && !gx.rect; }

/* A coarse texture that turns into a fine one close by, such as the ground at the dam. */
static bool detail_active(void) { return sizes_active() && (rdp.mode_h >> 17 & 3) == 2; }

static void load_blending(void)
{
    int shift = cycle_type() == CYCLE_2 ? 16 : 18;
    int source_alpha = (rdp.mode_l >> (shift + 8)) & 3; /* A */
    int memory = (rdp.mode_l >> (shift + 4)) & 3;       /* M */
    int memory_alpha = (rdp.mode_l >> shift) & 3;       /* B */
    int threshold = 0;
    bool dissolve = cycle_type() < CYCLE_COPY && (rdp.mode_l & 3) == 3 && !(rdp.mode_l & FORCE_BL);

    if (dissolve) /* the N64 leaves out random pixels; on average that is the same as mixing */
        GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    else if (cycle_type() >= CYCLE_COPY || !(rdp.mode_l & FORCE_BL) || memory != 1 || source_alpha == 3)
        GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_COPY);
    else
        GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA,
                        memory_alpha == 0 ? GX_BL_INVSRCALPHA : memory_alpha == 2 ? GX_BL_ONE : GX_BL_ZERO,
                        GX_LO_CLEAR);

    if (cycle_type() == CYCLE_COPY)
        threshold = rdp.mode_l & 3 ? 1 : 0;
    else if ((rdp.mode_l & 3) == 1)
        threshold = (rdp.blend & 0xFF) ? (rdp.blend & 0xFF) : 1;
    else if (rdp.mode_l & CVG_X_ALPHA)
        threshold = rdp.mode_l & FORCE_BL ? 1 : 128;
    GX_SetAlphaCompare(threshold ? GX_GEQUAL : GX_ALWAYS, threshold, GX_AOP_AND, GX_ALWAYS, 0);
    GX_SetZCompLoc(threshold ? GX_FALSE : GX_TRUE);
}

/* close: the part in front of the near plane. There the depth on the N64 is always 0, so it
 * always wins; comparing it ourselves goes wrong in the last bit. */
static void load_depth_mode(bool close)
{
    bool depth = !gx.rect && (rsp.geometry_mode & G_ZBUFFER);
    bool test = depth && (rdp.mode_l & Z_CMP), write = depth && (rdp.mode_l & Z_UPD);

    GX_SetZMode(test || write, test && !close ? GX_LEQUAL : GX_ALWAYS, write);
}

static void load_mode(void)
{
    uint32_t cull = rsp.geometry_mode & (G_CULL_FRONT | G_CULL_BACK);
    RdpCombinerUse use = {false, false};
    int stages = 1;
    bool detail = false;

    /* N64: the front is counter-clockwise. GX: clockwise. So the other way round. */
    if (gx.rect || !cull)
        GX_SetCullMode(GX_CULL_NONE);
    else if (cull == G_CULL_BACK)
        GX_SetCullMode(GX_CULL_FRONT);
    else if (cull == G_CULL_FRONT)
        GX_SetCullMode(GX_CULL_BACK);
    else
        GX_SetCullMode(GX_CULL_ALL);
    load_depth_mode(false);

    if (cycle_type() == CYCLE_FILL) {
        GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
        GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    } else if (cycle_type() == CYCLE_COPY) {
        use.texture0 = true;
        GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLORNULL);
        GX_SetTevOp(GX_TEVSTAGE0, GX_REPLACE);
    } else {
        bool two = cycle_type() == CYCLE_2;

        use = rdp_combiner_use(rdp.combine_w0, rdp.combine_w1, two);
        detail = use.texture0 && use.texture1 && detail_active();
        stages = rdp_combiner_apply(rdp.combine_w0, rdp.combine_w1, two, detail);
        if (fog_active() && (rsp.geometry_mode & G_FOG)) {
            GX_SetTevOrder(stages, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
            GX_SetTevKColorSel(stages, GX_TEV_KCSEL_K1);
            GX_SetTevColorIn(stages, GX_CC_CPREV, GX_CC_KONST, GX_CC_RASA, GX_CC_ZERO);
            GX_SetTevColorOp(stages, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
            GX_SetTevAlphaIn(stages, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
            GX_SetTevAlphaOp(stages, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
            stages++;
        } else if (edge_fade_active()) {
            GX_SetTevOrder(stages, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
            GX_SetTevKColorSel(stages, GX_TEV_KCSEL_K1);
            GX_SetTevColorIn(stages, GX_CC_KONST, GX_CC_CPREV, GX_CC_RASA, GX_CC_ZERO);
            GX_SetTevColorOp(stages, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
            GX_SetTevAlphaIn(stages, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
            GX_SetTevAlphaOp(stages, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
            stages++;
        }
    }
    if (even_fog_active()) { /* colour * (1 - amount), and then + fog colour * amount */
        for (int i = 0; i < 2; i++, stages++) {
            GX_SetTevOrder(stages, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLORNULL);
            GX_SetTevKColorSel(stages, i ? GX_TEV_KCSEL_K2 : GX_TEV_KCSEL_K1_A);
            if (i)
                GX_SetTevColorIn(stages, GX_CC_KONST, GX_CC_ZERO, GX_CC_ZERO, GX_CC_CPREV);
            else
                GX_SetTevColorIn(stages, GX_CC_CPREV, GX_CC_ZERO, GX_CC_KONST, GX_CC_ZERO);
            GX_SetTevColorOp(stages, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
            GX_SetTevAlphaIn(stages, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
            GX_SetTevAlphaOp(stages, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        }
    }
    GX_SetNumTevStages(stages);
    GX_SetNumTexGens(detail ? 3 : use.texture1 ? 2 : use.texture0 ? 1 : 0);
    if (use.texture0 != gx.use[0] || use.texture1 != gx.use[1] || detail != gx.detail)
        dirty |= DIRTY_TEXTURE;
    gx.use[0] = use.texture0;
    gx.use[1] = use.texture1;
    gx.detail = detail;
    load_blending();
}

#define TEXTURE_PERSPECTIVE (1 << 19) /* in mode_h */

/* Has GX convert the texels to 0..1 of this texture. */
static void load_texture_matrix(int i, bool half)
{
    const RdpTexture *tex = &gx.texture[i];
    /* Without perspective correction the N64 counts texture positions for triangles half. */
    float scale = gx.rect || (rdp.mode_h & TEXTURE_PERSPECTIVE) ? 1.0f : 0.5f;
    Mtx m;

    memset(m, 0, sizeof(m));
    m[0][0] = tex->scale_s * scale;
    m[1][1] = tex->scale_t * scale;
    m[0][3] = tex->offset_s + (half ? tex->half_s : 0);
    m[1][3] = tex->offset_t + (half ? tex->half_t : 0);
    GX_LoadTexMtxImm(m, GX_TEXMTX0 + 3 * i, GX_MTX2x4);
}

static void load_textures(void)
{
    int tlut = (rdp.mode_h >> 14) & 3;
    bool smooth = ((rdp.mode_h >> 12) & 3) != 0 && cycle_type() != CYCLE_COPY;

    bool sizes = sizes_active();

    if (tlut < 2)
        tlut = 0;
    for (int i = 0; i < 2; i++)
        if (gx.use[i]) {
            /* With sizes, both textures are the same one; with detail, the first is the fine one. */
            int tile = gx.tile + (sizes && !gx.detail ? 0 : i);

            stats.binds++;
            rdp_bind_tile(tile, GX_TEXMAP0 + i, tlut, smooth,
                          sizes && (i || !gx.detail) ? rsp.texture_levels : 0, &gx.texture[i]);
            load_texture_matrix(i, smooth && !gx.rect);
        }
    if (gx.detail) {
        float scale = rdp.mode_h & TEXTURE_PERSPECTIVE ? 1.0f : 0.5f;
        Mtx m;

        memset(m, 0, sizeof(m));
        m[0][0] = scale * screen_scale_x(); /* the N64 counts in its own, larger pixels */
        m[1][1] = scale * screen_scale_y();
        GX_LoadTexMtxImm(m, GX_TEXMTX2, GX_MTX2x4);
        rdp_bind_closeness(GX_TEXMAP2, rdp.least_lod);
    }
}

/* Draws all collected triangles. Needed before a setting changes. */
static void flush(void)
{
    if (batch_count == 0)
        return;
    stats.flushes++;
    GX_Begin(GX_TRIANGLES, GX_VTXFMT0, batch_count);
    /* A vertex is 24 bytes: three times 8 bytes, exactly in the order GX expects. */
    for (const double *from = (const double *)batch, *end = (const double *)&batch[batch_count];
         from < end; from += 3) {
        volatile double *pipe = (volatile double *)wgPipe;

        *pipe = from[0];
        *pipe = from[1];
        *pipe = from[2];
    }
    GX_End();
    batch_count = 0;
}

/* Tells GX everything that has changed since the previous triangle. */
static void prepare(bool rect, int tile)
{
    uint64_t start, middle;

    if (rect != gx.rect)
        dirty |= DIRTY_PROJECTION | DIRTY_MODE | DIRTY_TEXTURE;
    if (tile != gx.tile)
        dirty |= DIRTY_TEXTURE;
    if (!dirty)
        return;
    flush();
    gx.rect = rect;
    gx.tile = tile;
    if (dirty & DIRTY_PROJECTION)
        load_projection();
    if (dirty & (DIRTY_PROJECTION | DIRTY_MODE))
        load_viewport();
    if (dirty & DIRTY_SCISSOR)
        load_scissor();
    if (dirty & DIRTY_COLORS)
        load_colors();
    start = gettime();
    if (dirty & DIRTY_MODE)
        load_mode(); /* may switch on DIRTY_TEXTURE */
    middle = gettime();
    if (dirty & DIRTY_TEXTURE)
        load_textures();
    stats.mode_ticks += middle - start;
    stats.texture_ticks += gettime() - middle;
    dirty = 0;
}

static void set_geometry_mode(uint32_t new_mode)
{
    if ((new_mode ^ rsp.geometry_mode) & (G_CULL_FRONT | G_CULL_BACK | G_ZBUFFER | G_FOG))
        dirty |= DIRTY_MODE;
    rsp.geometry_mode = new_mode;
}

static void cmd_matrix(uint32_t flags, const N64Mtx *address)
{
    float matrix[4][4];

    if (!address)
        return;
    ps_read_matrix(matrix, address);
    if (flags & G_MTX_PROJECTION) {
        if (flags & G_MTX_LOAD)
            memcpy(rsp.projection, matrix, sizeof(matrix));
        else
            ps_multiply(rsp.projection, matrix, rsp.projection);
        dirty |= DIRTY_PROJECTION;
    } else {
        rsp.lights_dirty = true;
        if ((flags & G_MTX_PUSH) && rsp.modelview_top < MATRIX_STACK - 1) {
            memcpy(rsp.modelview[rsp.modelview_top + 1], rsp.modelview[rsp.modelview_top],
                   sizeof(matrix));
            rsp.modelview_top++;
        }
        if (flags & G_MTX_LOAD)
            memcpy(rsp.modelview[rsp.modelview_top], matrix, sizeof(matrix));
        else
            ps_multiply(rsp.modelview[rsp.modelview_top], matrix,
                        rsp.modelview[rsp.modelview_top]);
    }
    rsp.combined_dirty = true;
}

static void cmd_pop_matrix(void)
{
    if (rsp.modelview_top > 0)
        rsp.modelview_top--;
    rsp.lights_dirty = rsp.combined_dirty = true;
}

/* ---- Light ---- */

/* Turns a direction back to the axes of the model, so that it fits the normals. */
static void to_model_space(float out[3], const int8_t dir[3])
{
    const float (*m)[4] = (const float (*)[4])rsp.modelview[rsp.modelview_top];
    float length = 0;

    for (int i = 0; i < 3; i++) {
        out[i] = m[i][0] * dir[0] + m[i][1] * dir[1] + m[i][2] * dir[2];
        length += out[i] * out[i];
    }
    if (length > 0) {
        length = 1.0f / fast_sqrtf(length);
        for (int i = 0; i < 3; i++)
            out[i] *= length;
    }
}

static void update_lights(void)
{
    for (int i = 0; i < rsp.light_count; i++) {
        to_model_space(rsp.light_dirs[i], rsp.lights[i].direction);
        for (int c = 0; c < 3; c++)
            rsp.light_colors[i][c] = rsp.lights[i].color[c];
    }
    for (int i = 0; i < 2; i++)
        to_model_space(rsp.look_dirs[i], rsp.look_at[i]);
    rsp.lights_dirty = false;
}

static float dot(const float a[3], const float b[3])
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static void light_vertex(uint8_t out[3], const float normal[3])
{
    const uint8_t *ambient = rsp.lights[rsp.light_count].color;
    float r = ambient[0], g = ambient[1], b = ambient[2];

    for (int i = 0; i < rsp.light_count; i++) {
        float strength = dot(normal, rsp.light_dirs[i]);

        if (strength > 0) {
            r += strength * rsp.light_colors[i][0];
            g += strength * rsp.light_colors[i][1];
            b += strength * rsp.light_colors[i][2];
        }
    }
    out[0] = ps_to_byte(r);
    out[1] = ps_to_byte(g);
    out[2] = ps_to_byte(b);
}

/* Light and reflection for a point with a normal instead of a colour. */
static void shade_vertex(ClipVertex *out, const Vtx *in, uint32_t mode)
{
    float normal[3];

    for (int c = 0; c < 3; c++)
        normal[c] = (int8_t)in->color[c] * (1.0f / 127.0f);
    out->color[3] = in->color[3];
    light_vertex(out->color, normal);
    if (mode & G_TEXTURE_GEN) { /* reflection: the texture follows the normal */
        float u = dot(normal, rsp.look_dirs[0]), v = dot(normal, rsp.look_dirs[1]);

        if (mode & G_TEXTURE_GEN_LINEAR) {
            /* approximation of acos, good enough for a reflection */
            u *= 0.6366f + 0.3634f * u * u;
            v *= 0.6366f + 0.3634f * v * v;
        }
        out->s = (u + 1.0f) * 16384.0f * rsp.texture_scale[0];
        out->t = (v + 1.0f) * 16384.0f * rsp.texture_scale[1];
    }
}

/* Points are transformed right away, with the matrix that applies at that moment. */
static void cmd_vertices(const Vtx *in, int count, int first)
{
    uint32_t mode = rsp.geometry_mode;
    ClipVertex *out = &rsp.vertices[first];
    float edges[VERTEX_SLOTS][4] __attribute__((aligned(8)));
    const uint32_t *edge = (const uint32_t *)edges;

    if (count > VERTEX_SLOTS - first)
        count = VERTEX_SLOTS - first;
    if (!in || count <= 0)
        return;
    if (rsp.combined_dirty) {
        ps_multiply(rsp.combined, rsp.modelview[rsp.modelview_top], rsp.projection);
        rsp.combined_dirty = false;
    }
    if ((mode & G_LIGHTING) && rsp.lights_dirty)
        update_lights();
    ps_transform(out, edges, in, count, (const float (*)[4])rsp.combined, rsp.texture_scale);
    stats.vertices += count;
    for (; count > 0; count--, in++, out++, edge += 4) {
        /* the minus sign of a float is the highest bit */
        out->outside = (edge[0] >> 31) | (edge[1] >> 31) << 1 | (edge[2] >> 31) << 2 | (edge[3] >> 31) << 3;
        if (out->z < -out->w)
            out->outside |= TOO_CLOSE;
        if (mode & G_LIGHTING)
            shade_vertex(out, in, mode);
        else
            *(uint32_t *)out->color = *(const uint32_t *)in->color;
        if (mode & G_FOG)
            out->color[3] = ps_to_byte(out->w > 0 ? out->z / out->w * rsp.fog_scale + rsp.fog_offset : 0);
    }
}

static inline void copy_vertex(OutVertex *out, const ClipVertex *in, bool perspective)
{
    float depth = perspective ? -in->w : in->z, xy, st;
    uint32_t color = *(const uint32_t *)in->color;

    __asm__ volatile("psq_l %0, 0(%2), 0, 0\n psq_l %1, 16(%2), 0, 0\n"
                     "psq_st %0, 0(%3), 0, 0\n psq_st %1, 16(%3), 0, 0"
                     : "=&f"(xy), "=&f"(st) : "b"(in), "b"(out) : "memory");
    out->z = depth;
    out->color = color;
}

static uint8_t fog_at(const ClipVertex *v)
{
    float depth = v->z > -v->w ? v->z / v->w : -1.0f, fog = depth * rsp.fog_scale + rsp.fog_offset;

    return fog <= 0 ? 0 : fog >= 255 ? 255 : fog;
}

/* Keeps the part of a polygon where by_z*z + by_w*w >= edge. Gives the number of corners. */
static int cut_polygon(ClipVertex *out, const ClipVertex *in, int count, float by_z, float by_w, float edge)
{
    int kept = 0;

    for (int i = 0; i < count; i++) {
        const ClipVertex *a = &in[i], *b = &in[(i + 1) % count];
        float from = a->z * by_z + a->w * by_w - edge, to = b->z * by_z + b->w * by_w - edge;

        if (from >= 0)
            out[kept++] = *a;
        if ((from >= 0) != (to >= 0)) {
            const float *fa = &a->x, *fb = &b->x;
            float step = from / (from - to), *f = &out[kept].x;

            for (int k = 0; k < 6; k++) /* x, y, z, w, s, t */
                f[k] = fa[k] + (fb[k] - fa[k]) * step;
            for (int k = 0; k < 4; k++)
                out[kept].color[k] = a->color[k] + ((float)b->color[k] - a->color[k]) * step;
            if (rsp.geometry_mode & G_FOG)
                out[kept].color[3] = fog_at(&out[kept]);
            kept++;
        }
    }
    return kept;
}

static void add_polygon(const ClipVertex *in, int count)
{
    if (batch_count + 3 * count > BATCH_VERTICES)
        flush();
    for (int i = 2; i < count; i++) {
        copy_vertex(&batch[batch_count++], &in[0], true);
        copy_vertex(&batch[batch_count++], &in[i - 1], true);
        copy_vertex(&batch[batch_count++], &in[i], true);
    }
}

/*
 * A triangle that reaches past the near plane, for example a wall you are standing
 * against. GX clips there, so you could look through the wall. The N64 goes on
 * drawing up to the camera, at the smallest depth. So that front part goes separately.
 *
 * edge: up to which z/w (times -1) the front part runs; 1 is the near plane.
 */
static void add_close_triangle(const ClipVertex *corners[3], int flat_corner, float edge)
{
    ClipVertex whole[3], cut[5], close[5];
    Mtx44 m;
    int count;

    for (int i = 0; i < 3; i++) {
        whole[i] = *corners[i];
        if (!(rsp.geometry_mode & G_SHADING_SMOOTH))
            memcpy(whole[i].color, corners[flat_corner]->color, 3);
    }
    add_polygon(cut, cut_polygon(cut, whole, 3, 1.0f, edge, 0.0f));
    count = cut_polygon(cut, whole, 3, -1.0f, -edge, 0.0f);
    count = cut_polygon(close, cut, count, 0.0f, 1.0f, 0.01f);
    if (count < 3)
        return;
    flush();
    memset(m, 0, sizeof(m));
    m[0][0] = m[1][1] = 1.0f;
    m[2][2] = 0.99999f; /* just behind the near plane everywhere */
    m[3][2] = -1.0f;
    GX_LoadProjectionMtx(m, GX_PERSPECTIVE);
    load_depth_mode(true);
    add_polygon(close, count);
    flush();
    load_projection();
    load_depth_mode(false);
}

/*
 * The game rounds the corners of a bullet hole, so that part of it sinks just behind the wall.
 * Right in front of the camera that difference is large and a wedge of wall showed through the
 * hole. So for decals the front part starts slightly further away.
 */
#define DECAL_EDGE 0.8f

static bool decal_is_close(const ClipVertex *corners[3])
{
    for (int i = 0; i < 3; i++)
        if (corners[i]->z < -DECAL_EDGE * corners[i]->w)
            return true;
    return false;
}

/* flat_corner: which corner sets the colour when G_SHADING_SMOOTH is off. */
static void add_triangle(int a, int b, int c, int flat_corner)
{
    const ClipVertex *corners[3] = {&rsp.vertices[a & 15], &rsp.vertices[b & 15], &rsp.vertices[c & 15]};
    OutVertex *out;

    /* If the triangle is completely outside one side of the screen, GX need not see it. */
    if (corners[0]->outside & corners[1]->outside & corners[2]->outside & OUTSIDE_VIEW)
        return;
    if (dirty || gx.rect || gx.tile != rsp.texture_tile)
        prepare(false, rsp.texture_tile);
    bool decal = (rdp.mode_l & (ZMODE_MASK | Z_CMP)) == (ZMODE_DECAL | Z_CMP);

    if (gx.perspective && (((corners[0]->outside | corners[1]->outside | corners[2]->outside) & TOO_CLOSE)
                           || (decal && decal_is_close(corners)))) {
        add_close_triangle(corners, flat_corner, decal ? DECAL_EDGE : 1.0f);
        stats.triangles++;
        return;
    }
    if (batch_count + 3 > BATCH_VERTICES)
        flush();
    out = &batch[batch_count];
    batch_count += 3;
    for (int i = 0; i < 3; i++)
        copy_vertex(&out[i], corners[i], gx.perspective);
    if (!gx.perspective) /* the N64 also draws what is too close, such as the portraits for multiplayer */
        for (int i = 0; i < 3; i++)
            if (out[i].z < -1.0f)
                out[i].z = -1.0f;
    if (!(rsp.geometry_mode & G_SHADING_SMOOTH))
        for (int i = 0; i < 3; i++)
            memcpy(&out[i].color, corners[flat_corner]->color, 3);
    stats.triangles++;
}

static void cmd_four_triangles(uint32_t w0, uint32_t w1)
{
    for (int i = 0; i < 4; i++) {
        int a = (w1 >> (i * 8)) & 15;
        int b = (w1 >> (i * 8 + 4)) & 15;
        int c = (w0 >> (i * 4)) & 15;

        if (a || b || c)
            add_triangle(a, b, c, 0);
    }
}

/* ---- Rectangles ---- */

/* Corners in N64 pixels, texture in texels. With flip, s and t run the other way round. */
static void add_rectangle(const float edge[4], const float tex[4], bool flip, uint32_t color)
{
    static const uint8_t corner[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
    float sx = 2.0f / rdp.screen_width, sy = 2.0f / (rdp.screen_width * 0.75f);

    if (batch_count + 6 > BATCH_VERTICES)
        flush();
    for (int i = 0; i < 6; i++) {
        OutVertex *out = &batch[batch_count++];
        int right = corner[i][0], down = corner[i][1];

        out->x = edge[right ? 2 : 0] * sx - 1.0f;
        out->y = 1.0f - edge[down ? 3 : 1] * sy;
        out->z = 0;
        out->color = color;
        out->s = tex[(flip ? down : right) ? 2 : 0];
        out->t = tex[(flip ? right : down) ? 3 : 1];
    }
    stats.rectangles++;
}

static void cmd_texture_rectangle(uint32_t w0, uint32_t w1, uint32_t st, uint32_t step, bool flip)
{
    float edge[4] = {((w1 >> 12) & 0xFFF) * 0.25f, (w1 & 0xFFF) * 0.25f,
                     ((w0 >> 12) & 0xFFF) * 0.25f, (w0 & 0xFFF) * 0.25f};
    float ds = (int16_t)(step >> 16) / 1024.0f, dt = (int16_t)step / 1024.0f, width, height;
    float tex[4] = {(int16_t)(st >> 16) / 32.0f, (int16_t)st / 32.0f};

    if (cycle_type() == CYCLE_COPY) { /* copies 4 texels at a time, up to and including the edge */
        ds *= 0.25f;
        edge[2] += 1;
        edge[3] += 1;
    } else { /* a pixel that is half covered counts on the N64 */
        edge[2] = __builtin_ceilf(edge[2]);
        edge[3] = __builtin_ceilf(edge[3]);
    }
    width = edge[2] - edge[0];
    height = edge[3] - edge[1];
    tex[2] = tex[0] + ds * (flip ? height : width);
    tex[3] = tex[1] + dt * (flip ? width : height);
    prepare(true, (w1 >> 24) & 7);
    add_rectangle(edge, tex, flip, 0xFFFFFFFF);
}

static void clear_depth(void)
{
    flush();
    prepare(true, gx.tile);
    GX_SetColorUpdate(GX_FALSE);
    GX_SetZMode(GX_TRUE, GX_ALWAYS, GX_TRUE);
    GX_SetZCompLoc(GX_TRUE);
    GX_SetViewport(0, 0, video_width(), video_height(), 1, 1); /* everything as far away as possible */
}

/*
 * Is the game clearing the depth buffer here? Then gives the screen line where it starts, else -1.
 * With more players the depth buffer is half a screen high. For the lower half the game therefore
 * points half a screen before it, but it does clear from the real start.
 */
static int depth_clear_row(void)
{
    uint32_t shift = rdp.color_image - rdp.depth_image;
    int row = (shift >> 1) / rdp.screen_width;

    if (shift == 0)
        return 0;
    return rdp.fill == 0xFFFCFFFC && cycle_type() == CYCLE_FILL && row < rdp.screen_width * 3 / 4 ? row : -1;
}

static void cmd_fill_rectangle(uint32_t w0, uint32_t w1)
{
    static const float no_texture[4];
    float edge[4] = {((w1 >> 12) & 0xFFF) * 0.25f, (w1 & 0xFFF) * 0.25f,
                     ((w0 >> 12) & 0xFFF) * 0.25f, (w0 & 0xFFF) * 0.25f};
    uint32_t color = 0xFFFFFFFF;

    if (cycle_type() >= CYCLE_COPY) {
        uint32_t c = rdp.fill & 0xFFFF;
        uint32_t r = c >> 11, g = (c >> 6) & 31, b = (c >> 1) & 31;

        edge[2] += 1;
        edge[3] += 1;
        color = (r << 3 | r >> 2) << 24 | (g << 3 | g >> 2) << 16 | (b << 3 | b >> 2) << 8 | 0xFF;
        if (test_script_pink() && edge[2] - edge[0] > 300 && edge[3] - edge[1] > 150)
            color = 0xFF00FFFF;
    }
    int row = depth_clear_row();
    if (row >= 0) {
        edge[1] += row;
        edge[3] += row;
        clear_depth();
        add_rectangle(edge, no_texture, false, color);
        flush();
        GX_SetColorUpdate(GX_TRUE);
        dirty |= DIRTY_MODE | DIRTY_PROJECTION;
        return;
    }
    prepare(true, gx.tile);
    add_rectangle(edge, no_texture, false, color);
}

/* ---- Sky ---- */

/* Triangles the game itself has already put on the screen; w is the distance to the viewer. */
static void cmd_screen_triangles(const ScreenVertex *in, int count)
{
    float sx = 2.0f / rdp.screen_width, sy = 2.0f / (rdp.screen_width * 0.75f);
    bool smooth = ((rdp.mode_h >> 12) & 3) != 0;
    Mtx44 m;

    if (!in)
        return;
    prepare(true, 0);
    flush();
    for (int i = 0; i < 2; i++)
        if (gx.use[i])
            load_texture_matrix(i, smooth);
    memset(m, 0, sizeof(m));
    m[0][0] = m[1][1] = 1.0f;
    m[2][2] = 1e-5f; /* just in front of the greatest depth everywhere */
    m[3][2] = -1.0f;
    GX_LoadProjectionMtx(m, GX_PERSPECTIVE);
    for (int i = 0; i < count; i++) {
        OutVertex *out = &batch[batch_count++];

        out->x = (in[i].x * sx - 1.0f) * in[i].w;
        out->y = (1.0f - in[i].y * sy) * in[i].w;
        out->z = -in[i].w;
        out->color = in[i].color;
        out->s = in[i].s;
        out->t = in[i].t;
    }
    flush();
    stats.triangles += count / 3;
    dirty |= DIRTY_PROJECTION | DIRTY_TEXTURE;
}

/* ---- Other commands ---- */

static void cmd_move_memory(int index, const void *data)
{
    if (!data)
        return;
    if (index == G_MV_VIEWPORT) {
        memcpy(&rsp.viewport, data, sizeof(rsp.viewport));
        dirty |= DIRTY_PROJECTION;
    } else if (index == G_MV_LOOKATX || index == G_MV_LOOKATY) {
        memcpy(rsp.look_at[index == G_MV_LOOKATY], ((const N64Light *)data)->direction, 3);
        rsp.lights_dirty = true;
    } else if (index >= G_MV_L0 && index <= G_MV_L0 + 2 * MAX_LIGHTS) {
        memcpy(&rsp.lights[(index - G_MV_L0) / 2], data, 12);
        rsp.lights_dirty = true;
    }
}

static void cmd_move_word(int index, int offset, uint32_t value)
{
    switch (index) {
    case G_MW_SEGMENT:
        segments[(offset >> 2) & 15] = value;
        break;
    case G_MW_NUMLIGHT:
        rsp.light_count = (int)((value & 0xFFFF) / 32) - 1;
        if (rsp.light_count < 0 || rsp.light_count > MAX_LIGHTS)
            rsp.light_count = 0;
        rsp.lights_dirty = true;
        break;
    case G_MW_FOG:
        rsp.fog_scale = (int16_t)(value >> 16);
        rsp.fog_offset = (int16_t)value;
        break;
    case G_MW_POINTS: { /* changes a vertex that is already loaded */
        ClipVertex *vertex = &rsp.vertices[(offset / 40) & 15];

        if (offset % 40 == 0x10) {
            *(uint32_t *)vertex->color = value;
        } else if (offset % 40 == 0x14) {
            vertex->s = (int16_t)(value >> 16) / 32.0f;
            vertex->t = (int16_t)value / 32.0f;
        }
        break;
    }
    default: /* GX does not need perspnorm and clip lines */
        break;
    }
}

static void set_other_mode(uint32_t *mode, uint32_t w0, uint32_t w1)
{
    uint32_t mask = ((1ull << (w0 & 0xFF)) - 1) << ((w0 >> 8) & 31), value = (*mode & ~mask) | w1;

    if (value != *mode) {
        *mode = value;
        dirty |= DIRTY_MODE | DIRTY_TEXTURE;
    }
}

static void set_color(uint32_t *color, uint32_t value)
{
    if (*color != value) {
        *color = value;
        dirty |= DIRTY_COLORS;
    }
}

static void begin_frame(void)
{
    static const float identity[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    Mtx gx_identity;

    memset(&rsp, 0, sizeof(rsp));
    memset(&rdp, 0, sizeof(rdp));
    memset(&stats, 0, sizeof(stats));
    memcpy(rsp.projection, identity, sizeof(identity));
    memcpy(rsp.modelview[0], identity, sizeof(identity));
    rsp.combined_dirty = true;
    rsp.look_at[0][0] = rsp.look_at[1][1] = 127; /* default: straight ahead */
    rsp.lights_dirty = true;
    rdp.screen_width = 320;
    rdp.scissor_w1 = 1280 << 12 | 960;
    rdp.depth_image = 1; /* none yet */

    guMtxIdentity(gx_identity);
    GX_LoadPosMtxImm(gx_identity, GX_PNMTX0);
    GX_SetCurrentMtx(GX_PNMTX0);

    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    GX_SetNumChans(1);
    GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
    GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_TEXMTX0);
    GX_SetTexCoordGen(GX_TEXCOORD1, GX_TG_MTX2x4, GX_TG_TEX0, GX_TEXMTX1);
    GX_SetTexCoordGen(GX_TEXCOORD2, GX_TG_MTX2x4, GX_TG_TEX0, GX_TEXMTX2);
    GX_SetColorUpdate(GX_TRUE);
    memset(&gx, 0, sizeof(gx));
    dirty = DIRTY_ALL;
}

Fast3dStats fast3d_run(const Gfx *list)
{
    const Gfx *return_to[DL_STACK];
    int depth = 0;

    GX_SetCurrentGXThread(); /* this thread has to wait when the command queue is full */
    ps_math_init();
    begin_frame();
    rdp_begin_frame();
    for (;;) {
        uint32_t w0 = list->w0, w1 = list->w1;

        list++;
        stats.commands++;
        stats.seen[w0 >> 24]++;
        switch (w0 >> 24) {
        /* ---- geometry ---- */
        case G_MTX:
            cmd_matrix((w0 >> 16) & 0xFF, resolve(w1));
            break;
        case G_POPMTX:
            cmd_pop_matrix();
            break;
        case G_MOVEMEM:
            cmd_move_memory((w0 >> 16) & 0xFF, resolve(w1));
            break;
        case G_MOVEWORD:
            cmd_move_word(w0 & 0xFF, (w0 >> 8) & 0xFFFF, w1);
            break;
        case G_VTX:
            cmd_vertices(resolve(w1), (w0 & 0xFFFF) / sizeof(Vtx), (w0 >> 16) & 15);
            break;
        case G_TRI1:
            add_triangle(((w1 >> 16) & 0xFF) / 10, ((w1 >> 8) & 0xFF) / 10, (w1 & 0xFF) / 10,
                         (w1 >> 24) % 3);
            break;
        case G_WII_SCREEN_TRIS:
            cmd_screen_triangles(resolve(w1), w0 & 0xFFFF);
            break;
        case G_TRI4:
            cmd_four_triangles(w0, w1);
            break;
        case G_SETGEOMETRYMODE:
            set_geometry_mode(rsp.geometry_mode | w1);
            break;
        case G_CLEARGEOMETRYMODE:
            set_geometry_mode(rsp.geometry_mode & ~w1);
            break;
        case G_TEXTURE:
            rsp.texture_scale[0] = (w1 >> 16) / (65536.0f * 32.0f);
            rsp.texture_scale[1] = (w1 & 0xFFFF) / (65536.0f * 32.0f);
            rsp.texture_tile = (w0 >> 8) & 7;
            if (rsp.texture_levels != (int)((w0 >> 11) & 7)) {
                rsp.texture_levels = (w0 >> 11) & 7;
                dirty |= DIRTY_TEXTURE;
            }
            rsp.texture_on = w0 & 0xFF;
            break;
        case G_DL:
            if (!(w0 & (1 << 16))) { /* call: continue here later */
                if (depth == DL_STACK) {
                    SYS_Report("fast3d: display lists nested too deeply\n");
                    break;
                }
                return_to[depth++] = list;
            }
            list = resolve(w1);
            if (list)
                break;
            if (depth == 0) {
                flush();
                return stats;
            }
            list = return_to[--depth]; /* skip this list */
            break;
        case G_ENDDL:
            if (depth == 0) {
                flush();
                return stats;
            }
            list = return_to[--depth];
            break;

        /* ---- settings of the drawing chip ---- */
        case G_SETOTHERMODE_H:
            set_other_mode(&rdp.mode_h, w0, w1);
            break;
        case G_SETOTHERMODE_L:
            set_other_mode(&rdp.mode_l, w0, w1);
            break;
        case G_SETCOMBINE:
            if (w0 != rdp.combine_w0 || w1 != rdp.combine_w1) {
                rdp.combine_w0 = w0;
                rdp.combine_w1 = w1;
                dirty |= DIRTY_MODE;
            }
            break;
        case G_SETPRIMCOLOR:
            if (rdp.prim_lod != (w0 & 0xFF))
                dirty |= DIRTY_COLORS;
            rdp.prim_lod = w0;
            if (rdp.least_lod != ((w0 >> 8) & 31)) {
                rdp.least_lod = (w0 >> 8) & 31;
                dirty |= DIRTY_TEXTURE;
            }
            set_color(&rdp.primitive, w1);
            break;
        case G_SETENVCOLOR:
            set_color(&rdp.environment, w1);
            break;
        case G_SETFOGCOLOR:
            if (!(rdp.fog & 0xFF) != !(w1 & 0xFF))
                dirty |= DIRTY_MODE; /* see even_fog_active */
            set_color(&rdp.fog, w1);
            break;
        case G_SETBLENDCOLOR:
            rdp.blend = w1;
            dirty |= DIRTY_MODE;
            break;
        case G_SETFILLCOLOR:
            rdp.fill = w1;
            break;
        case G_SETSCISSOR:
            if (rdp.scissor_w0 != w0 || rdp.scissor_w1 != w1) {
                rdp.scissor_w0 = w0;
                rdp.scissor_w1 = w1;
                dirty |= DIRTY_SCISSOR;
            }
            break;
        case G_SETCIMG:
            rdp.color_image = w1 & 0x3FFFFFFF; /* sometimes 80xxxxxx, sometimes 00xxxxxx for the same memory */
            if (rdp.screen_width != (int)(w0 & 0xFFF) + 1) {
                flush();
                rdp.screen_width = (w0 & 0xFFF) + 1;
                dirty |= DIRTY_SCISSOR | DIRTY_PROJECTION;
            }
            break;
        case G_SETZIMG:
            rdp.depth_image = w1 & 0x3FFFFFFF;
            break;

        /* ---- textures ---- */
        case G_SETTIMG:
            rdp_set_image(w0, resolve(w1));
            break;
        case G_SETTILE:
            rdp_set_tile(w0, w1);
            dirty |= DIRTY_TEXTURE;
            break;
        case G_SETTILESIZE:
            rdp_set_tile_size(w0, w1);
            dirty |= DIRTY_TEXTURE;
            break;
        case G_LOADBLOCK:
            rdp_load_block(w0, w1);
            dirty |= DIRTY_TEXTURE;
            break;
        case G_LOADTILE:
            rdp_load_tile(w0, w1);
            dirty |= DIRTY_TEXTURE;
            break;
        case G_LOADTLUT:
            rdp_load_palette(w0, w1);
            dirty |= DIRTY_TEXTURE;
            break;

        /* ---- rectangles ---- */
        case G_FILLRECT:
            cmd_fill_rectangle(w0, w1);
            break;
        case G_TEXRECT:
        case G_TEXRECTFLIP: /* the next two commands hold the texture positions */
            cmd_texture_rectangle(w0, w1, list[0].w1, list[1].w1, w0 >> 24 == G_TEXRECTFLIP);
            list += 2;
            break;

        case G_NOOP:
#ifdef COOP
            if ((w1 & ~3) == 0x57415400 && watch_half != (int)(w1 & 3)) { /* coop_watch_screen */
                flush();
                watch_half = w1 & 3;
                dirty |= DIRTY_SCISSOR | DIRTY_PROJECTION;
            }
#endif
            break;
        case G_SPNOOP:
        case G_RDPHALF_1:
        case G_RDPHALF_2:
        case G_RDPFULLSYNC:
        case G_RDPTILESYNC:
        case G_RDPPIPESYNC:
        case G_RDPLOADSYNC:
            break; /* GX takes care of this itself */
        default:
            if (stats.unknown++ == 0)
                SYS_Report("fast3d: unknown command %08x %08x\n", (unsigned)w0, (unsigned)w1);
            break;
        }
    }
}
