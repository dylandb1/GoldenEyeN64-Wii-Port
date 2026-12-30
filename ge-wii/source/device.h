/*
 * device.h: what a connected controller is doing right now, whatever its make.
 *
 * input.c divides the devices over the players. With wii_pointer and wii_player_controls the
 * game asks for what an N64 controller did not have: pointing and separate extra buttons.
 */
#ifndef DEVICE_H
#define DEVICE_H

#include <stdbool.h>
#include <stdint.h>

enum {
    N64_A = 0x8000, N64_B = 0x4000, N64_Z = 0x2000, N64_START = 0x1000,
    N64_UP = 0x0800, N64_DOWN = 0x0400, N64_LEFT = 0x0200, N64_RIGHT = 0x0100,
    N64_L = 0x0020, N64_R = 0x0010,
    N64_C_UP = 0x0008, N64_C_DOWN = 0x0004, N64_C_LEFT = 0x0002, N64_C_RIGHT = 0x0001,
};

typedef struct {
    bool present;
    uint16_t buttons;      /* as N64 buttons */
    int8_t stick_x, stick_y;
    /* Wii Remote only: */
    bool remote;
    bool crouch, previous_weapon, detonate;
    bool pointing;
    float point_x, point_y; /* -1 to 1; y points down */
} Device;

/* remote.c: four Wii Remotes. In a menu the buttons mean something else than during play. */
#define REMOTES 4
void remote_read(Device out[REMOTES], const bool in_menu[REMOTES]);
void remote_rumble(int remote, bool on);
void nunchuk_link_check(int remote, unsigned extension, bool fresh); /* nunchuk_link.c */

/* usb_n64.c: the Nintendo 64 controller for the Switch, on a USB cable. */
void usb_n64_read(Device *out);
void usb_n64_rumble(bool on);

#endif
