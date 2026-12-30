/*
 * test_switch_pad.c: checks source/switch_pad.c against an imitation N64 controller.
 * To run: bash ge-wii/tools/mk.sh padtest
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../source/device.h"
#include "../source/switch_pad.h"

static uint8_t queue[32][64];
static int head, tail, drop, unplugged, mode, handshakes, vibrating, stay, silent_memory, user_data;
static uint8_t last_rumble[8];

static uint8_t *add(void) { uint8_t *p = queue[tail++ % 32]; memset(p, 0, 64); return p; }
static void pack(uint8_t *b, int x, int y) { b[0] = x; b[1] = x >> 8 | (y & 15) << 4; b[2] = y >> 4; }

int switch_send(const uint8_t *p)
{
    if (unplugged) return -1;
    if (p[0] == 0x80 && p[1] != 4) {
        if (drop && drop--) return 64;
        handshakes++;
        uint8_t *r = add(); r[0] = 0x81; r[1] = p[1];
    } else if (p[0] == 0x80) stay = 1;
    else if (p[0] == 0x10) memcpy(last_rumble, p + 2, 8);
    else if (p[0] == 1) {
        uint8_t *noise = add(); noise[0] = 0x30; /* there is always a state in between */
        if (p[10] == 0x10 && silent_memory) return 64;
        uint8_t *r = add(); r[0] = 0x21; r[13] = 0x80; r[14] = p[10];
        if (p[10] == 3) mode = p[11];
        if (p[10] == 0x48) vibrating = p[11];
        if (p[10] == 0x10) {
            int address = p[11] | p[12] << 8;
            memcpy(r + 15, p + 11, 5);
            memset(r + 20, 0xFF, p[15]);
            uint8_t *d = address == 0x603D ? r + 20 : r + 22;
            if (address == 0x603D || user_data) {
                if (address == 0x8010) r[20] = 0xB2, r[21] = 0xA1;
                pack(d, 1300, 1200); pack(d + 3, 2000, 2100); pack(d + 6, 1250, 1350);
            }
        }
    }
    return 64;
}
int switch_receive(uint8_t *p, int ms) { (void)ms; if (unplugged) return -1; if (head == tail) return 0; memcpy(p, queue[head++ % 32], 64); return 64; }

static SwitchPad pad;
static void state(int b3, int b4, int b5, int x, int y)
{
    uint8_t p[64] = {0x30, 0, 0x91, b3, b4, b5};
    pack(p + 6, x, y);
    assert(switch_pad_parse(&pad, p, 64));
}

int main(void)
{
    assert(switch_pad_start(&pad) && handshakes == 3 && stay && mode == 0x30 && vibrating == 1);
    assert(pad.x.low == 750 && pad.x.center == 2000 && pad.x.high == 3300);
    state(0, 0, 0, 2000, 2100); assert(!pad.buttons && !pad.stick_x && !pad.stick_y);
    state(0, 0, 0, 3300, 750);  assert(pad.stick_x == 80 && pad.stick_y == -80);
    state(0, 0, 0, 4095, 0);    assert(pad.stick_x == 80 && pad.stick_y == -80);
    state(0, 0, 0, 1375, 2700); assert(pad.stick_x == -40 && pad.stick_y == 40);
    static const struct { int b[3], n64; } k[] = {
        {{8,0,0},N64_A},{{4,0,0},N64_B},{{0,0,0x80},N64_Z},{{0,0,0x40},N64_L},{{0x40,0,0},N64_R},{{0,2,0},N64_START},
        {{1,0,0},N64_C_UP},{{0x80,0,0},N64_C_DOWN},{{2,0,0},N64_C_LEFT},{{0,1,0},N64_C_RIGHT},
        {{0,0,2},N64_UP},{{0,0,1},N64_DOWN},{{0,0,8},N64_LEFT},{{0,0,4},N64_RIGHT},{{0,0x30,0},0}};
    for (unsigned i = 0; i < sizeof(k) / sizeof(k[0]); i++) { state(k[i].b[0], k[i].b[1], k[i].b[2], 2000, 2100); assert(pad.buttons == k[i].n64); }
    assert(switch_pad_rumble(&pad, true) == 64 && last_rumble[0] == 0x74 && switch_pad_rumble(&pad, false) == 64 && last_rumble[0] == 0);
    uint8_t other[64] = {0x3F}; assert(!switch_pad_parse(&pad, other, 64) && !switch_pad_parse(&pad, other, 0));

    head = tail = 0; user_data = 1; drop = 1; assert(switch_pad_start(&pad) && pad.x.high == 3300); /* an answer got lost */
    head = tail = 0; silent_memory = 1; assert(switch_pad_start(&pad) && pad.x.center == 2048);
    head = tail = 0; drop = 99; assert(!switch_pad_start(&pad));
    unplugged = 1; assert(!switch_pad_start(&pad));
    puts("switch_pad: all good");
    return 0;
}
