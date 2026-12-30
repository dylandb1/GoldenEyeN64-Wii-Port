/*
 * Deliberately without gccore.h: the Wii library and the N64 code use the same
 * names (Vtx, Mtx) for different things. So game code may only see this header.
 */
#ifndef WII_VIDEO_H
#define WII_VIDEO_H

#include <stdbool.h>
#include <stdint.h>

/* Prepares the screen, GX and the controllers, with a background colour. */
void video_init(uint8_t red, uint8_t green, uint8_t blue);
/* Shows the drawn frame and waits for the next refresh. */
void video_present(void);
/* Prepares the drawn frame for the next refresh, without waiting. */
void video_swap(void);
/* Throws the drawn frame away without showing it. */
void video_discard(void);
/* From now on shows ordinary text (printf) on the screen. */
void video_console(void);
/* True as soon as the player presses HOME (Wii Remote) or START (GameCube). */
bool video_should_quit(void);
/* Writes a line to Dolphin's log. */
void video_log(const char *format, ...) __attribute__((format(printf, 1, 2)));

/* Waits until GX has finished everything, so that used memory is free again. */
void video_finish(void);

/* The frame on the screen, two bytes per pixel (Y Cb Y Cr), and its size. NULL if there is none yet. */
const void *video_shown(int *width, int *height);

/* Size of the drawing surface in pixels. */
int video_width(void);
int video_height(void);

#endif
