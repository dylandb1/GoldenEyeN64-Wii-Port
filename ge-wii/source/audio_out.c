/*
 * audio_out.c: brings the game's sound to the speakers.
 *
 * The game delivers 22,050 values per second, the Wii plays 48,000. The audio chip keeps asking
 * for a new block (interrupt); that is when we convert one from the stock.
 */
#define Vtx OgcVtx
#include <gccore.h>
#undef Vtx
#include <stdbool.h>
#include <string.h>

#include "audio.h"

#define STOCK      8192 /* power of 2; in pairs of left and right */
#define BLOCK      256  /* pairs per block: 5 ms */
#define OUTPUT     48000
#define RESERVE    320  /* this much extra is kept ready, so the sound never runs out */

static int16_t stock[STOCK][2];
static volatile uint32_t written, read; /* keep counting up; the place is modulo STOCK */
static uint32_t position, step, last_size;
static int16_t blocks[2][BLOCK][2] __attribute__((aligned(32)));
static int next_block;
static AudioStats stats = {0, STOCK};

/* Between two values: a smooth curve through the surrounding four. t runs from 0 to 4096. */
static inline int between(int a, int b, int c, int d, int t)
{
    int c1 = c - a, c2 = 2 * a - 5 * b + 4 * c - d, c3 = d - a + 3 * (b - c);
    int v = b + ((((((c3 * t >> 12) + c2) * t >> 12) + c1) * t) >> 13);

    return v < -32768 ? -32768 : v > 32767 ? 32767 : v;
}

static void fill(int16_t out[][2])
{
    uint32_t available = written - read;
    bool empty = false;

    if (available < stats.lowest)
        stats.lowest = available;
    for (int i = 0; i < BLOCK; i++) {
        const int16_t *a, *b, *c, *d;
        int t = position >> 4;

        if (written - read < 4) { /* empty: let the sound fade out instead of clicking */
            const int16_t *last = i ? out[i - 1] : blocks[next_block ^ 1][BLOCK - 1];

            out[i][0] = last[0] - last[0] / 32;
            out[i][1] = last[1] - last[1] / 32;
            empty = true;
            continue;
        }
        a = stock[read % STOCK];
        b = stock[(read + 1) % STOCK];
        c = stock[(read + 2) % STOCK];
        d = stock[(read + 3) % STOCK];
        out[i][0] = between(a[0], b[0], c[0], d[0], t);
        out[i][1] = between(a[1], b[1], c[1], d[1], t);
        position += step;
        read += position >> 16;
        position &= 0xFFFF;
    }
    stats.underruns += empty;
    DCFlushRange(out, BLOCK * 4);
}

/* The chip starts on the block that is ready; prepare the next one. */
static void on_block(void)
{
    fill(blocks[next_block]);
    AUDIO_InitDMA((u32)blocks[next_block], BLOCK * 4);
    next_block ^= 1;
}

int32_t osAiSetFrequency(uint32_t frequency)
{
    step = (uint32_t)((uint64_t)frequency * 65536 / OUTPUT);
    AUDIO_Init(NULL);
    AUDIO_SetDSPSampleRate(AI_SAMPLERATE_48KHZ);
    AUDIO_RegisterDMACallback(on_block);
    memset(blocks, 0, sizeof(blocks));
    DCFlushRange(blocks, sizeof(blocks));
    AUDIO_InitDMA((u32)blocks[0], BLOCK * 4);
    next_block = 1;
    AUDIO_StartDMA();
    return frequency;
}

int32_t osAiSetNextBuffer(const int16_t (*data)[2], uint32_t size)
{
    uint32_t count = size / 4, at = written;

    if (STOCK - (written - read) < count) /* full: only possible if the game runs far too fast */
        return -1;
    for (uint32_t i = 0; i < count; i++) {
        stock[(at + i) % STOCK][0] = data[i][0];
        stock[(at + i) % STOCK][1] = data[i][1];
    }
    written = at + count;
    last_size = count;
    return 0;
}

/*
 * On the N64: what is left of the buffer now playing; the next one does not count. The game
 * uses this to make exactly enough. We leave out our reserve, so it maintains itself.
 */
uint32_t osAiGetLength(void)
{
    uint32_t left = written - read, hidden = last_size + RESERVE;

    return left > hidden ? (left - hidden) * 4 : 0;
}

AudioStats audio_stats(void)
{
    uint32_t level = IRQ_Disable();
    AudioStats result = stats;

    stats = (AudioStats){0, STOCK};
    IRQ_Restore(level);
    return result;
}
