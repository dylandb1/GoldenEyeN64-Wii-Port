/* audio.h: the N64's sound on the Wii. */
#ifndef AUDIO_H
#define AUDIO_H

#include <stdint.h>

#define AUDIO_TABLE_SIZE 512
/* The table of 64 times 4 numbers the chip uses to change the pitch. */
void audio_set_table(const void *table);

/* Runs a list of audio commands; the result ends up in the game's memory. */
void audio_run(const uint32_t *list, uint32_t bytes);

typedef struct { uint32_t underruns, lowest; } AudioStats;
/* How often the sound ran out, and the least that was ready, since the last call. */
AudioStats audio_stats(void);

#endif
