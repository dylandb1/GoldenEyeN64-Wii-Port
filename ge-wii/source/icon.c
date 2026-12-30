/*
 * icon.c: makes the picture for the Homebrew Channel from the logo in the intro.
 *
 * The logo belongs to the game, so it is not in the source code. It comes from the user's own
 * ROM: once the intro shows it, we shrink that frame and save it as icon.png.
 */
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "icon.h"
#include "wii_video.h"

#define WIDTH    128 /* the size the Homebrew Channel asks for */
#define HEIGHT   48
#define MARGIN   5
#define ROW      (1 + WIDTH * 3) /* a PNG line starts with the number of its filter */
#define RAW      (HEIGHT * ROW)
#define BRIGHT   40 /* from here on it is logo and not background */
#define LOGO_ON  60 /* 1/60 seconds after which the logo is there */
#define LOGO_END 170
#define MENU_LOGO 4 /* MENU_GOLDENEYE_LOGO */

extern int32_t current_menu, g_MenuTimer; /* front.c */

static char place[128]; /* empty: nothing to do */

void icon_init(const char *program, const char *device)
{
    const char *end = program ? strrchr(program, '/') : NULL;
    FILE *file;

    if (end && strchr(program, ':'))
        snprintf(place, sizeof(place), "%.*s/icon.png", (int)(end - program), program);
    else
        snprintf(place, sizeof(place), "%s/apps/goldeneye/icon.png", device);
    file = fopen(place, "rb");
    if (file) { /* there is one already, leave it alone */
        fclose(file);
        place[0] = 0;
    }
}

static uint8_t limit(int value) { return value < 0 ? 0 : value > 255 ? 255 : value; }

/* Shrinks the bright part of the frame to a picture with a golden edge. False if there is no logo. */
static bool shrink(const uint8_t *frame, int width, int height, uint8_t *raw)
{
    int left = width, right = 0, top = height, bottom = 0, w = WIDTH - 2 * MARGIN, h, x0, y0;

    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
            if (frame[(y * width + x) * 2] > BRIGHT) {
                if (x < left) left = x;
                if (x >= right) right = x + 1;
                if (y < top) top = y;
                if (y >= bottom) bottom = y + 1;
            }
    if (right - left < 2 * w || bottom - top < HEIGHT)
        return false;
    h = w * (bottom - top) * 13 / ((right - left) * 10); /* slightly taller, easier to read this small */
    if (h > HEIGHT - 2 * MARGIN)
        h = HEIGHT - 2 * MARGIN;
    x0 = MARGIN;
    y0 = (HEIGHT - h) / 2;
    memset(raw, 0, RAW);
    for (int y = 0; y < HEIGHT; y++)
        for (int x = 0; x < WIDTH; x++) {
            uint8_t *out = raw + y * ROW + 1 + x * 3;

            if (y == 0 || y == HEIGHT - 1 || x == 0 || x == WIDTH - 1) {
                out[0] = 200, out[1] = 160, out[2] = 40;
            } else if (x >= x0 && x < x0 + w && y >= y0 && y < y0 + h) {
                int x1 = left + (x - x0) * (right - left) / w, x2 = left + (x - x0 + 1) * (right - left) / w;
                int y1 = top + (y - y0) * (bottom - top) / h, y2 = top + (y - y0 + 1) * (bottom - top) / h;
                int luma = 0, blue = 0, red = 0, count = 0;

                if (y2 == y1)
                    y2++;
                for (int v = y1; v < y2; v++)
                    for (int u = x1; u < x2; u++, count++) { /* two pixels share their colour: Y Cb Y Cr */
                        const uint8_t *pair = frame + (v * width + (u & ~1)) * 2;

                        luma += pair[u & 1 ? 2 : 0];
                        blue += pair[1];
                        red += pair[3];
                    }
                luma = (luma / count - 16) * 298;
                blue = blue / count - 128;
                red = red / count - 128;
                out[0] = limit((luma + 409 * red) >> 8);
                out[1] = limit((luma - 100 * blue - 208 * red) >> 8);
                out[2] = limit((luma + 516 * blue) >> 8);
            }
        }
    return true;
}

static uint8_t *number(uint8_t *out, uint32_t value)
{
    for (int shift = 24; shift >= 0; shift -= 8)
        *out++ = value >> shift;
    return out;
}

/* Adds length and checksum to a part whose name and contents are already in place. */
static uint8_t *part(uint8_t *start, uint32_t length)
{
    uint32_t sum = ~0u;

    number(start, length);
    for (uint32_t i = 0; i < length + 4; i++) {
        sum ^= start[4 + i];
        for (int bit = 0; bit < 8; bit++)
            sum = sum >> 1 ^ (sum & 1 ? 0xEDB88320 : 0);
    }
    return number(start + 8 + length, ~sum);
}

/* A PNG without compression: small enough, and it needs no library. */
static bool write_png(const uint8_t *raw)
{
    static const uint8_t start[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    static const uint8_t block[] = {0x78, 0x01, 1, RAW & 255, RAW >> 8, ~RAW & 255, (~RAW >> 8) & 255};
    static uint8_t png[RAW + 128];
    uint32_t a = 1, b = 0;
    uint8_t *out = png + sizeof(start);
    FILE *file;
    bool good;

    memcpy(png, start, sizeof(start));
    memcpy(out + 4, "IHDR", 4);
    number(number(out + 8, WIDTH), HEIGHT);
    memcpy(out + 16, "\x08\x02\0\0", 5); /* 8 bits per colour, RGB */
    out = part(out, 13);
    memcpy(out + 4, "IDAT", 4);
    memcpy(out + 8, block, sizeof(block));
    memcpy(out + 8 + sizeof(block), raw, RAW);
    for (int i = 0; i < RAW; i++) {
        a = (a + raw[i]) % 65521;
        b = (b + a) % 65521;
    }
    number(out + 8 + sizeof(block) + RAW, b << 16 | a);
    out = part(out, sizeof(block) + RAW + 4);
    memcpy(out + 4, "IEND", 4);
    out = part(out, 0);
    file = fopen(place, "wb");
    if (!file)
        return false;
    good = fwrite(png, 1, out - png, file) == (size_t)(out - png);
    good = fclose(file) == 0 && good;
    if (!good)
        remove(place);
    return good;
}

void icon_update(void)
{
    int width, height;
    const void *shown;
    uint8_t *frame, *raw;

    if (!place[0] || current_menu != MENU_LOGO || g_MenuTimer < LOGO_ON || g_MenuTimer > LOGO_END)
        return;
    shown = video_shown(&width, &height);
    frame = malloc(width * height * 2);
    raw = malloc(RAW);
    if (shown && frame && raw) {
        memcpy(frame, shown, width * height * 2);
        if (shrink(frame, width, height, raw)) {
            video_log("icon %s\n", write_png(raw) ? "saved" : "could not be saved");
            place[0] = 0;
        }
    }
    free(frame);
    free(raw);
}
