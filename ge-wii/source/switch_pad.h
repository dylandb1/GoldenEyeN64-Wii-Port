/*
 * switch_pad.h: the conversation with a Switch controller over USB.
 *
 * Is independent of the Wii, so that tools/test_switch_pad.c can check it on an ordinary computer.
 * The order and the numbers come from hid-nintendo.c (Linux) and SDL_hidapi_switch.c.
 */
#ifndef SWITCH_PAD_H
#define SWITCH_PAD_H

#include <stdbool.h>
#include <stdint.h>

#define SWITCH_PACKET 64

/* Sends 64 bytes; negative if the controller is gone. */
int switch_send(const uint8_t packet[SWITCH_PACKET]);
/* Waits this long for a message; 0 if nothing came, negative if the controller is gone. */
int switch_receive(uint8_t packet[SWITCH_PACKET], int milliseconds);

typedef struct { int low, center, high; } StickRange;

typedef struct {
    uint8_t counter;
    StickRange x, y;
    uint16_t buttons;        /* as N64 buttons */
    int8_t stick_x, stick_y; /* -80 to 80 */
} SwitchPad;

bool switch_pad_start(SwitchPad *pad);
bool switch_pad_parse(SwitchPad *pad, const uint8_t *packet, int length);
int switch_pad_rumble(SwitchPad *pad, bool on);

#endif
