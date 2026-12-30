/*
 * n64_gbi.h: the part of the N64 drawing commands we support.
 *
 * A display list is a row of 8 byte commands. The first byte says which
 * command it is, the rest is data. The codes are those of GoldenEye: the
 * old "Fast3D", plus G_TRI4, an addition by Rare.
 */
#ifndef N64_GBI_H
#define N64_GBI_H

#include <stdint.h>

typedef struct {
    uint32_t w0, w1;
} Gfx;

/* Vertex as the N64 stores it: 16 bytes. */
typedef struct {
    int16_t pos[3];
    uint16_t flag;
    int16_t tex[2];
    uint8_t color[4];
} Vtx;

/* Fixed point matrix (s15.16): first all whole parts, then all fractions. */
typedef struct {
    int16_t whole[4][4];
    uint16_t fraction[4][4];
} N64Mtx;

_Static_assert(sizeof(Gfx) == 8, "Gfx should be 8 bytes");
_Static_assert(sizeof(Vtx) == 16, "Vtx should be 16 bytes");
_Static_assert(sizeof(N64Mtx) == 64, "N64Mtx should be 64 bytes");

enum {
    G_MTX = 0x01,
    G_WII_SCREEN_TRIS = 0x02, /* our own addition: the sky, see sky.c */
    G_VTX = 0x04,
    G_DL = 0x06,
    G_SPNOOP = 0x00,
    G_MOVEMEM = 0x03,
    G_TRI4 = 0xB1,
    G_RDPHALF_2 = 0xB3,
    G_RDPHALF_1 = 0xB4,
    G_CLEARGEOMETRYMODE = 0xB6,
    G_SETGEOMETRYMODE = 0xB7,
    G_ENDDL = 0xB8,
    G_SETOTHERMODE_L = 0xB9,
    G_SETOTHERMODE_H = 0xBA,
    G_TEXTURE = 0xBB,
    G_MOVEWORD = 0xBC,
    G_POPMTX = 0xBD,
    G_TRI1 = 0xBF,
    /* From here on, commands for the drawing chip (RDP) itself. */
    G_NOOP = 0xC0,
    G_TEXRECT = 0xE4,
    G_TEXRECTFLIP = 0xE5,
    G_RDPLOADSYNC = 0xE6,
    G_RDPPIPESYNC = 0xE7,
    G_RDPTILESYNC = 0xE8,
    G_RDPFULLSYNC = 0xE9,
    G_SETSCISSOR = 0xED,
    G_LOADTLUT = 0xF0,
    G_SETTILESIZE = 0xF2,
    G_LOADBLOCK = 0xF3,
    G_LOADTILE = 0xF4,
    G_SETTILE = 0xF5,
    G_FILLRECT = 0xF6,
    G_SETFILLCOLOR = 0xF7,
    G_SETFOGCOLOR = 0xF8,
    G_SETBLENDCOLOR = 0xF9,
    G_SETPRIMCOLOR = 0xFA,
    G_SETENVCOLOR = 0xFB,
    G_SETCOMBINE = 0xFC,
    G_SETTIMG = 0xFD,
    G_SETZIMG = 0xFE,
    G_SETCIMG = 0xFF,
};

/* Places for G_MOVEWORD and G_MOVEMEM. */
#define G_MW_NUMLIGHT 0x02
#define G_MW_SEGMENT  0x06
#define G_MW_FOG      0x08
#define G_MW_POINTS   0x0C
#define G_MV_VIEWPORT 0x80
#define G_MV_LOOKATY  0x82
#define G_MV_LOOKATX  0x84
#define G_MV_L0       0x86

/* Bits in the drawing chip's "other mode". */
enum { CYCLE_1, CYCLE_2, CYCLE_COPY, CYCLE_FILL };
#define Z_CMP       0x0010
#define Z_UPD       0x0020
#define ZMODE_MASK  0x0C00
#define ZMODE_DECAL 0x0C00
#define CVG_X_ALPHA 0x1000
#define FORCE_BL    0x4000

/* Flags for G_MTX. */
#define G_MTX_MODELVIEW  0x00
#define G_MTX_PROJECTION 0x01
#define G_MTX_MUL        0x00
#define G_MTX_LOAD       0x02
#define G_MTX_NOPUSH     0x00
#define G_MTX_PUSH       0x04

/* Flags for G_SETGEOMETRYMODE and G_CLEARGEOMETRYMODE. */
#define G_ZBUFFER        0x00000001
#define G_SHADE          0x00000004
#define G_SHADING_SMOOTH 0x00000200
#define G_CULL_FRONT     0x00001000
#define G_CULL_BACK      0x00002000
#define G_FOG            0x00010000
#define G_LIGHTING       0x00020000
#define G_TEXTURE_GEN        0x00040000
#define G_TEXTURE_GEN_LINEAR 0x00080000

#define GBI_CMD(op, rest) (((uint32_t)(op) << 24) | (uint32_t)(rest))

#define gsSPMatrix(m, flags)      {GBI_CMD(G_MTX, ((flags) << 16) | sizeof(N64Mtx)), (uint32_t)(m)}
#define gsSPPopMatrix(which)      {GBI_CMD(G_POPMTX, 0), (which)}
#define gsSPVertex(v, n, first)   {GBI_CMD(G_VTX, ((((n) - 1) << 4 | (first)) << 16) | (sizeof(Vtx) * (n))), (uint32_t)(v)}
#define gsSPDisplayList(dl)       {GBI_CMD(G_DL, 0), (uint32_t)(dl)}
#define gsSPBranchList(dl)        {GBI_CMD(G_DL, 1 << 16), (uint32_t)(dl)}
#define gsSPEndDisplayList()      {GBI_CMD(G_ENDDL, 0), 0}
#define gsSPSetGeometryMode(f)    {GBI_CMD(G_SETGEOMETRYMODE, 0), (f)}
#define gsSPClearGeometryMode(f)  {GBI_CMD(G_CLEARGEOMETRYMODE, 0), (f)}
#define gsSP1Triangle(a, b, c, flag) \
    {GBI_CMD(G_TRI1, 0), ((uint32_t)(flag) << 24) | ((a) * 10) << 16 | ((b) * 10) << 8 | ((c) * 10)}
/* Four triangles in one command; 0,0,0 means "no triangle". */
#define gsSP4Triangles(a1, b1, c1, a2, b2, c2, a3, b3, c3, a4, b4, c4) \
    {GBI_CMD(G_TRI4, (c4) << 12 | (c3) << 8 | (c2) << 4 | (c1)), \
     (uint32_t)(b4) << 28 | (a4) << 24 | (b3) << 20 | (a3) << 16 | \
     (b2) << 12 | (a2) << 8 | (b1) << 4 | (a1)}

#endif
