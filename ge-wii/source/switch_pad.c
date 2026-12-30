/* switch_pad.c: see switch_pad.h. */
#include "switch_pad.h"

#include <string.h>

#include "device.h"

#define FULL 80
#define REPLY_MS 100
#define TRIES 3

enum { OUT_COMMAND = 0x01, OUT_RUMBLE = 0x10, OUT_USB = 0x80 };
enum { IN_REPLY = 0x21, IN_STATE = 0x30, IN_USB = 0x81 };
enum { USB_HANDSHAKE = 2, USB_FASTER = 3, USB_STAY = 4 };
enum { SET_MODE = 0x03, READ_MEMORY = 0x10, SET_VIBRATION = 0x48 };

static const uint8_t rumble_off[4] = {0x00, 0x00, 0x01, 0x40};
static const uint8_t rumble_on[4] = {0x74, 0xC8, 0x3D, 0x72};

/* Skips messages that did not ask for it; ordinary states keep coming in between. */
static int wait_for(uint8_t *packet, int id, int position, int value)
{
    for (int i = 0; i < 24; i++) {
        int length = switch_receive(packet, REPLY_MS);

        if (length <= 0)
            return length;
        if (packet[0] == id && length > position && packet[position] == value)
            return length;
    }
    return 0;
}

static int usb_command(int command, bool answer)
{
    uint8_t packet[SWITCH_PACKET];
    int result = 0;

    for (int i = 0; i < TRIES && result == 0; i++) {
        memset(packet, 0, sizeof(packet));
        packet[0] = OUT_USB;
        packet[1] = command;
        result = switch_send(packet);
        if (result < 0 || !answer)
            return result;
        result = wait_for(packet, IN_USB, 1, command);
    }
    return result;
}

static void fill_rumble(SwitchPad *pad, uint8_t *packet, bool on)
{
    packet[1] = pad->counter++ & 0xF;
    memcpy(packet + 2, on ? rumble_on : rumble_off, 4);
    memcpy(packet + 6, on ? rumble_on : rumble_off, 4);
}

static int command(SwitchPad *pad, int id, const uint8_t *data, int size, uint8_t *reply)
{
    uint8_t packet[SWITCH_PACKET];
    int result = 0;

    for (int i = 0; i < TRIES && result == 0; i++) {
        memset(packet, 0, sizeof(packet));
        packet[0] = OUT_COMMAND;
        fill_rumble(pad, packet, false);
        packet[10] = id;
        memcpy(packet + 11, data, size);
        result = switch_send(packet);
        if (result < 0)
            return result;
        result = wait_for(reply, IN_REPLY, 14, id);
    }
    return result;
}

/* Reads from the controller's memory, which says how far its own stick reaches. */
static bool read_memory(SwitchPad *pad, uint32_t address, uint8_t *out, int size)
{
    uint8_t reply[SWITCH_PACKET];
    uint8_t ask[5] = {address, address >> 8, address >> 16, address >> 24, size};
    int length = command(pad, READ_MEMORY, ask, sizeof(ask), reply);

    if (length < 20 + size || memcmp(reply + 15, ask, 4) != 0)
        return false;
    memcpy(out, reply + 20, size);
    return true;
}

/* Two 12 bit numbers in three bytes. */
static void unpack(const uint8_t *b, int *x, int *y)
{
    *x = b[0] | (b[1] & 0x0F) << 8;
    *y = b[1] >> 4 | b[2] << 4;
}

static StickRange range(int above, int center, int below)
{
    StickRange r = {center - below, center, center + above};

    if (center < 1000 || center > 3100 || above < 500 || below < 500 || above > 2047 || below > 2047)
        r = (StickRange){2048 - 1400, 2048, 2048 + 1400};
    return r;
}

static void calibrate(SwitchPad *pad)
{
    uint8_t user[11], factory[9];
    const uint8_t *data = NULL;
    int above_x = 0, above_y = 0, center_x = 0, center_y = 0, below_x = 0, below_y = 0;

    if (read_memory(pad, 0x8010, user, sizeof(user)) && user[0] == 0xB2 && user[1] == 0xA1)
        data = user + 2;
    else if (read_memory(pad, 0x603D, factory, sizeof(factory)))
        data = factory;
    if (data) {
        unpack(data, &above_x, &above_y);
        unpack(data + 3, &center_x, &center_y);
        unpack(data + 6, &below_x, &below_y);
    }
    pad->x = range(above_x, center_x, below_x);
    pad->y = range(above_y, center_y, below_y);
}

bool switch_pad_start(SwitchPad *pad)
{
    uint8_t reply[SWITCH_PACKET];
    const uint8_t full = IN_STATE, enable = 1;

    memset(pad, 0, sizeof(*pad));
    if (usb_command(USB_HANDSHAKE, true) <= 0)
        return false;
    if (usb_command(USB_FASTER, true) < 0 || usb_command(USB_HANDSHAKE, true) < 0 ||
        usb_command(USB_STAY, false) < 0)
        return false;
    calibrate(pad);
    if (command(pad, SET_MODE, &full, 1, reply) < 0)
        return false;
    return command(pad, SET_VIBRATION, &enable, 1, reply) >= 0;
}

static int8_t axis(const StickRange *r, int value)
{
    int distance = value - r->center;

    distance = distance * FULL / (distance > 0 ? r->high - r->center : r->center - r->low);
    return distance > FULL ? FULL : distance < -FULL ? -FULL : distance;
}

bool switch_pad_parse(SwitchPad *pad, const uint8_t *packet, int length)
{
    static const struct { uint8_t byte, bit; uint16_t n64; } map[] = {
        {3, 0x08, N64_A},      {3, 0x04, N64_B},       {5, 0x80, N64_Z},      {4, 0x02, N64_START},
        {5, 0x40, N64_L},      {3, 0x40, N64_R},       {4, 0x08, N64_Z},
        {5, 0x02, N64_UP},     {5, 0x01, N64_DOWN},    {5, 0x08, N64_LEFT},   {5, 0x04, N64_RIGHT},
        {3, 0x01, N64_C_UP},   {3, 0x80, N64_C_DOWN},  {3, 0x02, N64_C_LEFT}, {4, 0x01, N64_C_RIGHT},
    };
    int x, y;

    if (length < 12 || (packet[0] != IN_STATE && packet[0] != IN_REPLY))
        return false;
    pad->buttons = 0;
    for (unsigned i = 0; i < sizeof(map) / sizeof(map[0]); i++)
        if (packet[map[i].byte] & map[i].bit)
            pad->buttons |= map[i].n64;
    unpack(packet + 6, &x, &y);
    pad->stick_x = axis(&pad->x, x);
    pad->stick_y = axis(&pad->y, y);
    return true;
}

int switch_pad_rumble(SwitchPad *pad, bool on)
{
    uint8_t packet[SWITCH_PACKET] = {OUT_RUMBLE};

    fill_rumble(pad, packet, on);
    return switch_send(packet);
}
