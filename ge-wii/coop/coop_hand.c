/*
 * coop_hand.c: gives every character their own hand and sleeve in their own view.
 *
 * The game only has the hand of Bond, as a part of each weapon that shows one. A player has a copy of that model in
 * memory, so right after loading it can be changed: slimmer for a woman, another skin, another sleeve. Everything is worked
 * out from the model in the ROM of the player; nothing of it is stored here.
 */
#include <ultra64.h>
#include <bondgame.h>
#include "game/player.h"
#include "game/front.h"
#include "game/bondview.h"
#include "game/image.h"
#include <math.h>

void modelIterateDisplayLists(ModelFileHeader *header, ModelNode **node, Gfx **list);

#define FILE_BYTES  0x10000
#define MAX_POINTS  1600
#define BUCKETS     1024

/* Corners of triangles in the same place, together one point of the skin. */
typedef struct { s16 x, y, z, next; ModelNode *part; f32 nx, ny, nz; } Point;

static Point points[MAX_POINTS];
static s16 buckets[BUCKETS];
static int point_count;
static u8 *file;
static u8 done[FILE_BYTES / sizeof(Vertex) + 1];
int coop_hand_paint; /* for tests: a colour for every texture */

/* The skin and the sleeve of a character, multiplied with the light grey of the model. Skin 0: like Bond. */
typedef struct { s16 body; u8 skin[3], sleeve[3]; } Look;

static const Look looks[] = {
    {BODY_Natalya_Skirt,            {0},             {120, 190, 205}},
    {BODY_Natalya_Jungle_Fatigues,  {0},             {105, 115, 90}},
    {BODY_Trevelyan_Janus,          {0},             {45, 45, 50}},
    {BODY_Trevelyan_006,            {0},             {45, 45, 50}},
    {BODY_Xenia,                    {0},             {60, 45, 45}},
    {BODY_Ourumov,                  {0},             {110, 100, 60}},
    {BODY_Boris,                    {0},             {165, 95, 50}},
    {BODY_Valentin_,                {0},             {60, 85, 95}},
    {BODY_Siberian_Guard_1_Mishkin, {0},             {50, 50, 52}},
    {BODY_Mayday,                   {125, 105, 100}, {130, 50, 110}},
    {BODY_Baron_Samedi,             {160, 125, 110}, {215, 210, 200}},
    {BODY_Jaws,                     {0},             {225, 225, 225}},
    {BODY_Oddjob,                   {0},             {40, 40, 50}},
    {BODY_Russian_Soldier,          {0},             {95, 125, 50}},
    {BODY_Russian_Infantry,         {0},             {150, 135, 90}},
    {BODY_Scientist_1_Male,         {0},             {235, 235, 235}},
    {BODY_Scientist_2_Female,       {0},             {235, 235, 235}},
    {BODY_Russian_Commandant,       {0},             {150, 115, 45}},
    {BODY_Janus_Marine,             {0},             {130, 130, 130}},
    {BODY_Naval_Officer,            {0},             {50, 95, 50}},
    {BODY_Helicopter_Pilot,         {0},             {55, 80, 150}},
    {BODY_St_Petersburg_Guard,      {0},             {90, 110, 130}},
    {BODY_Civilian_1_Female,        {0},             {50, 110, 115}},
    {BODY_Civilian_2,               {0},             {170, 205, 215}},
    {BODY_Civilian_3,               {0},             {70, 50, 95}},
    {BODY_Civilian_4,               {0},             {125, 60, 65}},
    {BODY_Arctic_Commando,          {0},             {125, 155, 190}},
    {BODY_Siberian_Guard_2,         {0},             {95, 80, 70}},
    {BODY_Siberian_Special_Forces,  {0},             {170, 170, 175}},
    {BODY_Jungle_Commando,          {0},             {95, 110, 50}},
    {BODY_Janus_Special_Forces,     {0},             {50, 55, 50}},
    {BODY_Moonraker_Elite_1_Male,   {0},             {225, 210, 70}},
    {BODY_Moonraker_Elite_2_Female, {0},             {225, 210, 70}},
    {BODY_Rosika,                   {0},             {230, 230, 230}},
};
static const Look *look; /* NULL: keeps the suit of Bond */
static bool woman;

static const Look *find_look(int body)
{
    for (int i = 0; i < ARRAYCOUNT(looks); i++)
        if (looks[i].body == body)
            return &looks[i];
    return NULL;
}

#define WHITE_CLOTH 0x645

/* 645: the white cuff of a shirt. The others are what is over it: a suit, a uniform, a coat. */
static bool is_sleeve(int texture)
{
    return texture == WHITE_CLOTH || texture == 0x666 || texture == 0x667 || texture == 0x63d || texture == 0x69f;
}

static bool is_skin(int texture) { return texture >= 0x6fc && texture <= 0x706; }

static Point *find_point(ModelNode *part, const Vertex *v)
{
    s16 *link = &buckets[(u32)(v->coord.x * 31 + v->coord.y * 337 + v->coord.z * 7) % BUCKETS];

    for (; *link >= 0; link = &points[*link].next) {
        Point *p = &points[*link];

        if (p->x == v->coord.x && p->y == v->coord.y && p->z == v->coord.z && p->part == part)
            return p;
    }
    if (point_count == MAX_POINTS)
        return NULL;
    *link = point_count;
    points[point_count] = (Point){v->coord.x, v->coord.y, v->coord.z, -1, part, 0, 0, 0};
    return &points[point_count++];
}

/* Adds the direction of a triangle to its three points; a large triangle counts for more. */
static void add_triangle(ModelNode *part, Vertex **corner, int texture)
{
    f32 ax = corner[1]->coord.x - corner[0]->coord.x, ay = corner[1]->coord.y - corner[0]->coord.y, az = corner[1]->coord.z - corner[0]->coord.z;
    f32 bx = corner[2]->coord.x - corner[0]->coord.x, by = corner[2]->coord.y - corner[0]->coord.y, bz = corner[2]->coord.z - corner[0]->coord.z;

    for (int i = 0; i < 3 && is_skin(texture); i++) {
        Point *p = find_point(part, corner[i]);

        if (p) {
            p->nx += ay * bz - az * by;
            p->ny += az * bx - ax * bz;
            p->nz += ax * by - ay * bx;
        }
    }
}

#define SLIMMER 3.0f /* a finger is about 20 wide; with more, gaps appear */
#define SMALLER 0.88f
/* Percent on the way to white; the least blue, or the skin turns grey. */
#define FAIRER_R 38
#define FAIRER_G 30
#define FAIRER_B 23

static coord3d middle; /* of the skin; the hand gets smaller around this */

/* Points count from the origin of their part, and that one from the part it is attached to. */
static coord3d origin(const ModelNode *part)
{
    coord3d sum = {0};

    for (; part; part = part->Parent) {
        if ((part->Opcode & 0xff) == MODELNODE_OPCODE_GROUP) {
            sum.x += part->Data->Group.Origin.x;
            sum.y += part->Data->Group.Origin.y;
            sum.z += part->Data->Group.Origin.z;
        }
    }
    return sum;
}

static void find_middle(void)
{
    middle = (coord3d){0};
    for (int i = 0; i < point_count; i++) {
        coord3d from = origin(points[i].part);

        middle.x += (points[i].x + from.x) / point_count;
        middle.y += (points[i].y + from.y) / point_count;
        middle.z += (points[i].z + from.z) / point_count;
    }
}

static s16 rounded(f32 x) { return (s16)(x < 0 ? x - 0.5f : x + 0.5f); }

static void shrink(ModelNode *part, Vertex *v)
{
    coord3d from = origin(part);

    v->coord.x = rounded(v->coord.x * SMALLER + (middle.x - from.x) * (1 - SMALLER));
    v->coord.y = rounded(v->coord.y * SMALLER + (middle.y - from.y) * (1 - SMALLER));
    v->coord.z = rounded(v->coord.z * SMALLER + (middle.z - from.z) * (1 - SMALLER));
}

static void colour(Vertex *v, const u8 *c)
{
    v->r = v->r * c[0] / 255;
    v->g = v->g * c[1] / 255;
    v->b = v->b * c[2] / 255;
}

static void change_triangle(ModelNode *part, Vertex **corner, int texture)
{
    static const u8 paint[][3] = {{255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 0}, {255, 0, 255}, {0, 255, 255}};

    for (int i = 0; i < 3; i++) {
        Vertex *v = corner[i];
        int number = ((u8 *)v - file) / sizeof(Vertex);

        if (done[number])
            continue;
        done[number] = 1;
        if (is_skin(texture)) {
            Point *p = woman ? find_point(part, v) : NULL;
            f32 size = p ? sqrtf(p->nx * p->nx + p->ny * p->ny + p->nz * p->nz) : 0;

            if (look && look->skin[0])
                colour(v, look->skin);
            if (size > 0) { /* every point goes in a bit, which makes thin parts slimmer than thick ones */
                v->coord.x -= rounded(p->nx / size * SLIMMER);
                v->coord.y -= rounded(p->ny / size * SLIMMER);
                v->coord.z -= rounded(p->nz / size * SLIMMER);
            }
        } else if (look && is_sleeve(texture)) {
            colour(v, look->sleeve);
        }
        if (woman && (is_skin(texture) || is_sleeve(texture)))
            shrink(part, v);
        if (coop_hand_paint && is_skin(texture)) {
            const u8 *c = paint[texture >= 0x701 ? texture - 0x701 : texture - 0x6fc];
            v->r = c[0];
            v->g = c[1];
            v->b = c[2];
        }
    }
}

/* Goes past all triangles of the model. */
static void each_triangle(ModelFileHeader *header, void (*action)(ModelNode *part, Vertex **corner, int texture))
{
    ModelNode *node = NULL, *previous = NULL;
    Vertex *cache[16] = {0};
    Gfx *list;

    for (modelIterateDisplayLists(header, &node, &list); node; modelIterateDisplayLists(header, &node, &list)) {
        int texture = 0;
        ModelNode *part = node->Parent;

        for (int i = 0; i < 16 && node != previous; i++) /* a second list of the same node goes on with the corners of the first */
            cache[i] = NULL;
        previous = node;
        while (part && (part->Opcode & 0xff) != MODELNODE_OPCODE_GROUP)
            part = part->Parent;
        for (u32 *c = (u32 *)(file + ((u32)list & 0xffffff)); c[0] >> 24 != (u8)G_ENDDL; c += 2) {
            int command = c[0] >> 24;

            if (command == 0xC0) { /* the number of a texture, only in the file */
                texture = c[1] & 0xfff;
                if (look && is_sleeve(texture)) /* the dark cloth over the cuff takes no colour */
                    c[1] = (c[1] & ~0xfff) | WHITE_CLOTH;
            } else if (command == G_VTX) {
                int first = (c[0] >> 16) & 15, count = ((c[0] >> 20) & 15) + 1;

                for (int i = 0; i < count && first + i < 16; i++) {
                    Vertex *v = (Vertex *)(file + (c[1] & 0xffffff)) + i;

                    cache[first + i] = c[1] >> 24 == 5 && (u8 *)v < file + FILE_BYTES ? v : NULL; /* 5: in this file */
                }
            } else if (command == (u8)G_TRI1) {
                Vertex *corner[3] = {cache[((c[1] >> 16) & 255) / 10 & 15], cache[((c[1] >> 8) & 255) / 10 & 15], cache[(c[1] & 255) / 10 & 15]};

                if (corner[0] && corner[1] && corner[2])
                    action(part, corner, texture);
            } else if (command == 0xB1) { /* four triangles */
                for (int i = 0; i < 4; i++) {
                    int x = (c[1] >> (i * 8)) & 15, y = (c[1] >> (i * 8 + 4)) & 15, z = (c[0] >> (i * 4)) & 15;
                    Vertex *corner[3] = {cache[x], cache[y], cache[z]};

                    if (x != y && corner[0] && corner[1] && corner[2])
                        action(part, corner, texture);
                }
            }
        }
    }
}

/* The model of a weapon has just been read, and its textures have not been looked up yet. */
void coop_dress_hand(ModelFileHeader *header)
{
    int hand = g_CurrentPlayer ? header - g_CurrentPlayer->copy_of_body_obj_header : -1;

    if (hand < 0 || hand > 1)
        return;
    look = find_look(get_player_mp_char_body(get_cur_playernum()));
    woman = get_player_mp_char_gender(get_cur_playernum()) == FEMALE;
    if (look) /* the watch has six sleeves; this one is a cuff with a sleeve over it */
        g_CurrentPlayer->bondtype = CUFF_BROSNAN;
    file = (u8 *)header->Switches;
    point_count = 0;
    for (int i = 0; i < BUCKETS; i++)
        buckets[i] = -1;
    for (int i = 0; i < sizeof(done); i++)
        done[i] = 0;
    each_triangle(header, add_triangle);
    find_middle();
    each_triangle(header, change_triangle);
}

/* Its textures are there now too, in the memory of this player. A light can only make a texture darker, so fairer skin has
 * to be done in the texture itself. */
void coop_dress_skin(ModelFileHeader *header, struct texpool *pool)
{
    int hand = g_CurrentPlayer ? header - g_CurrentPlayer->copy_of_body_obj_header : -1;

    if (hand < 0 || hand > 1 || !pool || !woman || (look && look->skin[0]))
        return;
    for (struct tex *t = pool->rightpos; t < pool->end; t++) {
        /* a texture goes on until the next one, which has 8 bytes in front of it */
        u16 *pixel = (u16 *)t->data, *end = (u16 *)(t > pool->rightpos ? t[-1].data - 8 : pool->leftpos);

        if (!is_skin(t->texturenum))
            continue;
        if (t->gbiformat == G_IM_FMT_CI) /* the colours are in a list at the end */
            pixel = end - ((t->unk0a + 1 + 3) & ~3);
        else if (t->gbiformat != G_IM_FMT_RGBA || t->depth != G_IM_SIZ_16b)
            continue;
        for (; pixel < end; pixel++) {
            int r = *pixel >> 11, g = (*pixel >> 6) & 31, b = (*pixel >> 1) & 31;

            r += ((31 - r) * FAIRER_R + 50) / 100;
            g += ((31 - g) * FAIRER_G + 50) / 100;
            b += ((31 - b) * FAIRER_B + 50) / 100;
            *pixel = r << 11 | g << 6 | b << 1 | (*pixel & 1);
        }
    }
}
