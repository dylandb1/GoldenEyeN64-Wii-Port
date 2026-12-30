/*
 * rdp_combiner.c: translates the N64's colour formula to TEV stages of GX.
 *
 * For each pixel the N64 calculates (A - B) * C + D once or twice, separately for colour and alpha.
 * A TEV stage can do D + (1 - C) * A + C * B. Often the formula fits in one stage; otherwise we
 * make it two: first D + A * C, then minus B * C.
 *
 * Fixed places: REG0 = primitive colour, REG1 = environment colour, KCOLOR0 = LOD values.
 * REG2 holds the second texture, or else the intermediate result.
 */
#define Vtx OgcVtx
#include <gccore.h>
#undef Vtx
#include <string.h>

#include "rdp.h"

enum { COMB, TEX0, TEX1, PRIM, SHADE, ENV, ONE, HALF, ZERO,
       COMB_A, TEX0_A, TEX1_A, PRIM_A, SHADE_A, ENV_A, LOD, PRIM_LOD };

typedef struct { uint8_t a, b, c, d; } Formula;
typedef struct { Formula color, alpha; } Cycle;

static const uint8_t color_a[16] = {COMB, TEX0, TEX1, PRIM, SHADE, ENV, ONE, HALF, ZERO, ZERO, ZERO, ZERO, ZERO, ZERO, ZERO, ZERO};
static const uint8_t color_b[16] = {COMB, TEX0, TEX1, PRIM, SHADE, ENV, ZERO, ZERO, ZERO, ZERO, ZERO, ZERO, ZERO, ZERO, ZERO, ZERO};
static const uint8_t color_c[16] = {COMB, TEX0, TEX1, PRIM, SHADE, ENV, ZERO, COMB_A, TEX0_A, TEX1_A, PRIM_A, SHADE_A, ENV_A, LOD, PRIM_LOD, ZERO};
static const uint8_t color_d[8] = {COMB, TEX0, TEX1, PRIM, SHADE, ENV, ONE, ZERO};
static const uint8_t alpha_abd[8] = {COMB, TEX0, TEX1, PRIM, SHADE, ENV, ONE, ZERO};
static const uint8_t alpha_c[8] = {LOD, TEX0, TEX1, PRIM, SHADE, ENV, PRIM_LOD, ZERO};

static const uint8_t color_arg[] = {
    GX_CC_CPREV, GX_CC_TEXC, GX_CC_C2, GX_CC_C0, GX_CC_RASC, GX_CC_C1, GX_CC_ONE, GX_CC_HALF,
    GX_CC_ZERO, GX_CC_APREV, GX_CC_TEXA, GX_CC_A2, GX_CC_A0, GX_CC_RASA, GX_CC_A1, GX_CC_KONST,
    GX_CC_KONST};
static const uint8_t alpha_arg[] = {
    GX_CA_APREV, GX_CA_TEXA, GX_CA_A2, GX_CA_A0, GX_CA_RASA, GX_CA_A1, GX_CA_KONST, GX_CA_KONST,
    GX_CA_ZERO, 0, 0, 0, 0, 0, 0, GX_CA_KONST, GX_CA_KONST};

/* Reduces a formula to its simplest form with the same result. */
static Formula simplify(Formula f)
{
    if (f.a == f.b || f.c == ZERO)
        f.a = f.b = f.c = ZERO;
    return f;
}

static void decode_formula(uint32_t w0, uint32_t w1, Cycle out[2])
{
    out[0].color = simplify((Formula){color_a[(w0 >> 20) & 15], color_b[(w1 >> 28) & 15],
                             (w0 >> 15) & 16 ? ZERO : color_c[(w0 >> 15) & 15], color_d[(w1 >> 15) & 7]});
    out[0].alpha = simplify((Formula){alpha_abd[(w0 >> 12) & 7], alpha_abd[(w1 >> 12) & 7],
                             alpha_c[(w0 >> 9) & 7], alpha_abd[(w1 >> 9) & 7]});
    out[1].color = simplify((Formula){color_a[(w0 >> 5) & 15], color_b[(w1 >> 24) & 15],
                             w0 & 16 ? ZERO : color_c[w0 & 15], color_d[(w1 >> 6) & 7]});
    out[1].alpha = simplify((Formula){alpha_abd[(w1 >> 21) & 7], alpha_abd[(w1 >> 3) & 7],
                             alpha_c[(w1 >> 18) & 7], alpha_abd[w1 & 7]});
}

/* The game keeps using the same formulas, so remember the result. */
static void decode(uint32_t w0, uint32_t w1, Cycle out[2])
{
    static struct { bool valid; uint32_t w0, w1; Cycle cycles[2]; } known[64];
    uint32_t mixed = w0 ^ w1 * 0x9E3779B1u;
    int slot = (mixed ^ mixed >> 15 ^ mixed >> 7) & 63;

    if (!known[slot].valid || known[slot].w0 != w0 || known[slot].w1 != w1) {
        decode_formula(w0, w1, known[slot].cycles);
        known[slot].valid = true;
        known[slot].w0 = w0;
        known[slot].w1 = w1;
    }
    memcpy(out, known[slot].cycles, sizeof(known[slot].cycles));
}

static bool uses(Formula f, int source)
{
    return f.a == source || f.b == source || f.c == source || f.d == source;
}

static bool cycle_uses(const Cycle *cycle, int color, int color_alpha)
{
    return uses(cycle->color, color) || uses(cycle->color, color_alpha) || uses(cycle->alpha, color);
}

RdpCombinerUse rdp_combiner_use(uint32_t w0, uint32_t w1, bool two_cycles)
{
    Cycle cycles[2];
    RdpCombinerUse use = {false, false};

    decode(w0, w1, cycles);
    for (int i = 0; i <= two_cycles; i++) {
        use.texture0 |= cycle_uses(&cycles[i], TEX0, TEX0_A);
        use.texture1 |= cycle_uses(&cycles[i], TEX1, TEX1_A);
    }
    return use;
}

/* Does the formula fit in one TEV stage? */
static bool fits(Formula f) { return f.b == ZERO || f.b == f.d; }

static void color_stage(int stage, Formula f, int out)
{
    int a = GX_CC_ZERO, b = color_arg[f.a], c = color_arg[f.c], d = color_arg[f.d];

    if (f.c == LOD || f.c == PRIM_LOD)
        GX_SetTevKColorSel(stage, f.c == LOD ? GX_TEV_KCSEL_K0_R : GX_TEV_KCSEL_K0_G);
    if (f.b != ZERO) { /* B equals D: blend from B to A */
        a = color_arg[f.b];
        d = GX_CC_ZERO;
    }
    GX_SetTevColorIn(stage, a, b, c, d);
    GX_SetTevColorOp(stage, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, out);
}

static void alpha_konst(int stage, Formula f)
{
    int sel = GX_TEV_KASEL_1;

    if (uses(f, LOD))
        sel = GX_TEV_KASEL_K0_R;
    else if (uses(f, PRIM_LOD))
        sel = GX_TEV_KASEL_K0_G;
    GX_SetTevKAlphaSel(stage, sel);
}

static void alpha_stage(int stage, Formula f, int out)
{
    int a = GX_CA_ZERO, b = alpha_arg[f.a], c = alpha_arg[f.c], d = alpha_arg[f.d];

    alpha_konst(stage, f);
    if (f.b != ZERO) {
        a = alpha_arg[f.b];
        d = GX_CA_ZERO;
    }
    GX_SetTevAlphaIn(stage, a, b, c, d);
    GX_SetTevAlphaOp(stage, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, out);
}

/* One cycle of the N64 costs one or two TEV stages. Gives the next free stage. */
static int emit(int stage, const Cycle *cycle, bool keep_reg2)
{
    static const Formula pass = {ZERO, ZERO, ZERO, COMB};
    Formula color = cycle->color, alpha = cycle->alpha;
    bool split_color = !fits(color), split_alpha = !fits(alpha);
    int scratch = keep_reg2 ? GX_TEVPREV : GX_TEVREG2;

    if (!split_color && !split_alpha) {
        color_stage(stage, color, GX_TEVPREV);
        alpha_stage(stage, alpha, GX_TEVPREV);
        return stage + 1;
    }
    if (split_color) {
        Formula first = {color.a, ZERO, color.c, color.d};

        color_stage(stage, first, scratch);
        GX_SetTevColorOp(stage, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, scratch);
        if (color.c == LOD || color.c == PRIM_LOD)
            GX_SetTevKColorSel(stage + 1, color.c == LOD ? GX_TEV_KCSEL_K0_R : GX_TEV_KCSEL_K0_G);
        GX_SetTevColorIn(stage + 1, GX_CC_ZERO, color_arg[color.b], color_arg[color.c],
                         keep_reg2 ? GX_CC_CPREV : GX_CC_C2);
        GX_SetTevColorOp(stage + 1, GX_TEV_SUB, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    } else {
        color_stage(stage, pass, GX_TEVPREV);
        color_stage(stage + 1, color, GX_TEVPREV);
    }
    if (split_alpha) {
        Formula first = {alpha.a, ZERO, alpha.c, alpha.d};

        alpha_stage(stage, first, scratch);
        GX_SetTevAlphaOp(stage, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, scratch);
        alpha_konst(stage + 1, alpha);
        GX_SetTevAlphaIn(stage + 1, GX_CA_ZERO, alpha_arg[alpha.b], alpha_arg[alpha.c],
                         keep_reg2 ? GX_CA_APREV : GX_CA_A2);
        GX_SetTevAlphaOp(stage + 1, GX_TEV_SUB, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    } else {
        alpha_stage(stage, pass, GX_TEVPREV);
        alpha_stage(stage + 1, alpha, GX_TEVPREV);
    }
    return stage + 2;
}

int rdp_combiner_apply(uint32_t w0, uint32_t w1, bool two_cycles, bool closeness)
{
    RdpCombinerUse use = rdp_combiner_use(w0, w1, two_cycles);
    Cycle cycles[2];
    int stage = 0, first;

    decode(w0, w1, cycles);
    if (use.texture1) { /* fetch the second texture first; a stage reads only one */
        GX_SetTevOrder(0, GX_TEXCOORD1, GX_TEXMAP1, GX_COLOR0A0);
        GX_SetTevColorIn(0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_TEXC);
        GX_SetTevAlphaIn(0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_TEXA);
        GX_SetTevColorOp(0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG2);
        GX_SetTevAlphaOp(0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG2);
        stage = 1;
    }
    if (closeness) { /* the first cycle has no previous result yet, so that place is free for it */
        GX_SetTevOrder(stage, GX_TEXCOORD2, GX_TEXMAP2, GX_COLORNULL);
        GX_SetTevOp(stage, GX_REPLACE);
        stage++;
        if (cycles[0].color.c == LOD)
            cycles[0].color.c = COMB;
        if (cycles[0].alpha.c == LOD)
            cycles[0].alpha.c = COMB;
    }
    first = stage;
    stage = emit(stage, &cycles[0], use.texture1);
    if (two_cycles) {
        Formula color = cycles[1].color, alpha = cycles[1].alpha;

        if (color.a != ZERO || color.d != COMB || alpha.a != ZERO || alpha.d != COMB)
            stage = emit(stage, &cycles[1], cycle_uses(&cycles[1], TEX1, TEX1_A));
    }
    for (int i = first; i < stage; i++)
        GX_SetTevOrder(i, use.texture0 ? GX_TEXCOORD0 : GX_TEXCOORDNULL,
                       use.texture0 ? GX_TEXMAP0 : GX_TEXMAP_NULL, GX_COLOR0A0);
    return stage;
}
