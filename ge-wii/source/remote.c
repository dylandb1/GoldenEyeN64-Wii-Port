/* remote.c: Wii Remote, with or without a Nunchuk. */
#include <gccore.h>
#include <string.h>
#include <wiiuse/wpad.h>

#include "device.h"
#include "test_script.h"

#define SCREEN_WIDTH  640
#define SCREEN_HEIGHT 480
#define POINT_REACH   1.1f  /* slightly wider, so that the edge of the screen is easy to reach */
#define POINT_MEMORY  90    /* for this many frames the last place holds when you point next to the screen */
#define STICK_FULL    80
#define DPAD_FULL     70
#define SHOOT         WPAD_BUTTON_B
#define ACT           WPAD_BUTTON_A

typedef struct { uint32_t remote; uint16_t n64; } ButtonMap;

static const ButtonMap playing[] = {
    {SHOOT, N64_Z}, {ACT, N64_B}, {WPAD_NUNCHUK_BUTTON_Z, N64_R}, {WPAD_BUTTON_PLUS, N64_A},
    {WPAD_BUTTON_HOME, N64_START}, {WPAD_BUTTON_1, N64_START}, {WPAD_BUTTON_2, N64_START},
};
static const ButtonMap in_menus[] = {
    {WPAD_BUTTON_A, N64_A}, {WPAD_BUTTON_B, N64_B}, {WPAD_BUTTON_PLUS, N64_START},
    {WPAD_BUTTON_HOME, N64_START}, {WPAD_BUTTON_1, N64_START}, {WPAD_BUTTON_2, N64_START},
    {WPAD_NUNCHUK_BUTTON_Z, N64_Z}, {WPAD_BUTTON_MINUS, N64_L},
};

static uint16_t translate(uint32_t held, const ButtonMap *map, size_t count)
{
    uint16_t result = 0;

    for (size_t i = 0; i < count; i++)
        if (held & map[i].remote)
            result |= map[i].n64;
    return result;
}

/* From the position of the stick to -80 to 80, using the calibration from the Nunchuk itself. */
static int8_t nunchuk_axis(int value, int low, int center, int high)
{
    int distance, reach;

    if (center < 80 || center > 176) /* no usable calibration */
        center = 128;
    distance = value - center;
    reach = distance > 0 ? high - center : center - low;
    if (reach < 50 || reach > 128) /* clone Nunchuks sometimes have an empty or odd calibration */
        reach = 95;
    distance = distance * STICK_FULL / reach;
    return distance > STICK_FULL ? STICK_FULL : distance < -STICK_FULL ? -STICK_FULL : distance;
}

/* Pointing: outside the screen the last place holds for a moment, so that you can keep turning. */
static void point(Device *out, int remote, bool valid, float x, float y)
{
    static struct { float x, y; int left; } last[REMOTES];

    if (valid) {
        last[remote].x = x < -1 ? -1 : x > 1 ? 1 : x;
        last[remote].y = y < -1 ? -1 : y > 1 ? 1 : y;
        last[remote].left = POINT_MEMORY;
    } else if (last[remote].left > 0) {
        last[remote].left--;
    }
    out->pointing = last[remote].left > 0;
    out->point_x = last[remote].x;
    out->point_y = last[remote].y;
}

static void convert(Device *out, int remote, uint32_t held, bool nunchuk, bool in_menu)
{
    static bool was_in_menu[REMOTES];
    static uint32_t ignored[REMOTES];
    int across = !!(held & WPAD_BUTTON_RIGHT) - !!(held & WPAD_BUTTON_LEFT);
    int up = !!(held & WPAD_BUTTON_UP) - !!(held & WPAD_BUTTON_DOWN);

    /* A button still held down when a menu opens or closes must not do anything there. */
    if (in_menu != was_in_menu[remote])
        ignored[remote] = held;
    was_in_menu[remote] = in_menu;
    ignored[remote] &= held;
    held &= ~ignored[remote];

    out->remote = true;
    if (in_menu)
        out->buttons = translate(held, in_menus, sizeof(in_menus) / sizeof(in_menus[0]));
    else
        out->buttons = translate(held, playing, sizeof(playing) / sizeof(playing[0]));

    if (in_menu || !nunchuk) { /* the cross replaces the stick */
        if (across)
            out->stick_x = across * DPAD_FULL;
        if (up)
            out->stick_y = up * DPAD_FULL;
    } else {
        if (held & WPAD_BUTTON_RIGHT) out->buttons |= N64_A;
        if (held & WPAD_BUTTON_UP)    out->buttons |= N64_C_UP;
        if (held & WPAD_BUTTON_DOWN)  out->buttons |= N64_C_DOWN;
    }
    if (!in_menu) {
        out->crouch = held & WPAD_NUNCHUK_BUTTON_C;
        out->previous_weapon = held & (WPAD_BUTTON_MINUS | (nunchuk ? WPAD_BUTTON_LEFT : 0));
        out->detonate = (held & (SHOOT | ACT)) == (SHOOT | ACT);
    }
}

static void read_one(int remote, Device *out, bool in_menu)
{
    static bool set_up[REMOTES];
    WPADData *data = WPAD_Data(remote);
    uint32_t type, held;
    bool nunchuk, fresh = !set_up[remote];

    out->present = WPAD_Probe(remote, &type) == WPAD_ERR_NONE;
    if (!out->present) {
        set_up[remote] = false;
        return;
    }
    if (!set_up[remote]) {
        WPAD_SetDataFormat(remote, WPAD_FMT_BTNS_ACC_IR);
        WPAD_SetVRes(remote, SCREEN_WIDTH, SCREEN_HEIGHT);
        set_up[remote] = true;
        SYS_Report("Wii Remote %d connected, extension %u\n", remote + 1, (unsigned)type);
    }
    nunchuk_link_check(remote, type, fresh);
    nunchuk = data->exp.type == WPAD_EXP_NUNCHUK;
    held = data->btns_h;
    if (!nunchuk)
        held &= 0xFFFF; /* other extensions use the same bits for other buttons */
    else {
        const joystick_t *js = &data->exp.nunchuk.js;

        out->stick_x = nunchuk_axis(js->pos.x, js->min.x, js->center.x, js->max.x);
        out->stick_y = nunchuk_axis(js->pos.y, js->min.y, js->center.y, js->max.y);
    }
    point(out, remote, data->ir.valid, (data->ir.x / (SCREEN_WIDTH / 2.0f) - 1) * POINT_REACH,
          (data->ir.y / (SCREEN_HEIGHT / 2.0f) - 1) * POINT_REACH);
    convert(out, remote, held, nunchuk, in_menu);
}

void remote_read(Device out[REMOTES], const bool in_menu[REMOTES])
{
    TestRemote test;

    WPAD_ScanPads();
    memset(out, 0, REMOTES * sizeof(*out));
    for (int i = 0; i < REMOTES; i++) {
        if (i == 0 && test_script_remote(&test)) {
            out[i].present = true;
            out[i].stick_x = test.stick_x;
            out[i].stick_y = test.stick_y;
            point(&out[i], i, test.pointing, test.x, test.y);
            convert(&out[i], i, test.buttons, true, in_menu[i]);
        } else {
            read_one(i, &out[i], in_menu[i]);
        }
    }
}

void remote_rumble(int remote, bool on)
{
    WPAD_Rumble(remote, on);
}
