/*
 * audio_mix.c: the arithmetic of the N64's audio chip.
 *
 * Every 1/30 second the game makes a list of commands: fetch a piece of sound, unpack it,
 * change the pitch, mix it with the rest. The chip did that in a 4 KB work memory;
 * every place mentioned in the commands refers to it.
 *
 * The meaning of aSetBuffer comes from goldeneye-pc-port (port/src/mixer.c, MIT). The reverb filter (pole_filter) is not in there.
 */
#include <stdbool.h>
#include <string.h>

#include "audio.h"

enum { SPNOOP, ADPCM, CLEARBUFF, ENVMIXER, LOADBUFF, RESAMPLE, SAVEBUFF, SEGMENT, SETBUFF, SETVOL,
       DMEMMOVE, LOADADPCM, MIXER, INTERLEAVE, POLEF, SETLOOP };
enum { A_INIT = 1, A_LOOP = 2, A_LEFT = 2, A_VOL = 4, A_AUX = 8 };

#define WORK_SIZE 4096
#define MARGIN    64 /* RESAMPLE writes a little before the start, ADPCM a little past the end */

static uint8_t work_memory[MARGIN + WORK_SIZE + 512] __attribute__((aligned(32)));
#define WORK(at) ((int16_t *)(work_memory + MARGIN + ((at) & (WORK_SIZE - 1) & ~1)))
#define WORK_BYTES(at) (work_memory + MARGIN + ((at) & (WORK_SIZE - 1)))

/* What aSetBuffer sets; most commands read their places and length from here. */
static struct { uint16_t in, out, count, dry_right, wet_left, wet_right; } buffer;
static struct { int16_t start[2], target[2]; int32_t rate[2]; int16_t dry, wet; } volume;
static int16_t book[16][8]; /* predictors for ADPCM, or the factors of the filter */
static const int16_t *loop_state;

/* What ENVMIXER remembers about a voice until the next time (at most 80 bytes in the game). */
typedef struct {
    int32_t value[2], rate[2];
    int16_t target[2], dry, wet;
} Envelope;

static inline int16_t clamp(int32_t v)
{
    return v != (int16_t)v ? (v < 0 ? -32768 : 32767) : v;
}

/* Sound data is always in main memory; the game gives the address without 0x80. */
static void *memory(uint32_t address)
{
    return (void *)((address & 0x01FFFFFF) | 0x80000000);
}

/* Compressed sound: per 16 values one header byte and 16 times 4 bits, the difference from a
 * prediction based on the two previous values. */
static void adpcm(int flags, int16_t *state)
{
    const uint8_t *in = WORK_BYTES(buffer.in);
    int16_t *out = WORK(buffer.out);
    int left = (buffer.count + 31) & ~31;

    if (buffer.out + 32 + left > WORK_SIZE)
        return;
    if (flags & A_INIT)
        memset(out, 0, 32);
    else
        memcpy(out, flags & A_LOOP ? loop_state : state, 32);
    out += 16;
    for (; left > 0; left -= 32) {
        int shift = *in >> 4;
        const int16_t *old2 = book[(*in & 7) * 2], *old1 = old2 + 8;

        in++;
        for (int half = 0; half < 2; half++, out += 8, in += 4) {
            int prev2 = out[-2], prev1 = out[-1], ins[8];

            for (int j = 0; j < 4; j++) {
                ins[j * 2] = (int16_t)(((int8_t)in[j] >> 4) << shift);
                ins[j * 2 + 1] = (int16_t)(((int8_t)(in[j] << 4) >> 4) << shift);
            }
            for (int j = 0; j < 8; j++) {
                int sum = old2[j] * prev2 + old1[j] * prev1 + (ins[j] << 11);

                for (int k = 0; k < j; k++)
                    sum += old1[j - 1 - k] * ins[k];
                out[j] = clamp(sum >> 11);
            }
        }
    }
    memcpy(state, out - 16, 32);
}

/* Read from the user's ROM at startup; see load_sound_table in main.c. */
static int16_t resample_table[64][4];

void audio_set_table(const void *table)
{
    memcpy(resample_table, table, sizeof(resample_table));
}

/* Changes the pitch: pitch is the step through the sound, with 0x8000 meaning "the same". */
static void resample(int flags, uint32_t pitch, int16_t *state)
{
    int16_t *in = WORK(buffer.in) - 4, *out = WORK(buffer.out);
    int count = ((buffer.count + 15) & ~15) / 2;
    uint32_t at;

    if (flags & A_INIT)
        memset(state, 0, 10);
    memcpy(in, state, 8);
    at = (uint16_t)state[4];
    pitch <<= 1;
    for (int i = 0; i < count; i++) {
        const int16_t *factor = resample_table[at >> 10];
        int sum = in[0] * factor[0] + in[1] * factor[1] + in[2] * factor[2] + in[3] * factor[3];

        out[i] = clamp((sum + 0x4000) >> 15);
        at += pitch;
        in += at >> 16;
        at &= 0xFFFF;
    }
    memcpy(state, in, 8);
    state[4] = at;
}

static inline void add_scaled(int16_t *out, int in, int gain)
{
    *out = clamp(*out + ((in * gain) >> 15));
}

/* Mixes a voice into four lanes: left and right, plain ("dry") and for the reverb ("wet"). */
static void envelope_mixer(int flags, Envelope *saved)
{
    const int16_t *in = WORK(buffer.in);
    int16_t *dry_left = WORK(buffer.out), *dry_right = WORK(buffer.dry_right);
    int16_t *wet_left = WORK(buffer.wet_left), *wet_right = WORK(buffer.wet_right);
    int count = buffer.count / 2, gain[4] = {0};
    Envelope e;

    if (flags & A_INIT) {
        for (int i = 0; i < 2; i++) {
            e.value[i] = volume.start[i] * 65536;
            e.rate[i] = volume.rate[i] >> 3;
            e.target[i] = volume.target[i];
        }
        e.dry = volume.dry;
        e.wet = volume.wet;
    } else {
        e = *saved;
    }
    for (int i = 0; i < count; i++) {
        if (i == 0 || e.rate[0] || e.rate[1]) { /* while the volume is changing: calculate again */
            for (int c = 0; c < 2; c++) {
                int64_t next = (int64_t)e.value[c] + e.rate[c];
                int32_t target = e.target[c] * 65536, level;

                if (e.rate[c] <= 0 ? next <= target : next >= target) {
                    next = target;
                    e.rate[c] = 0;
                }
                e.value[c] = next;
                level = e.value[c] >> 16;
                gain[c] = clamp((level * e.dry + 0x4000) >> 15);
                gain[c + 2] = clamp((level * e.wet + 0x4000) >> 15);
            }
        }
        add_scaled(&dry_left[i], in[i], gain[0]);
        add_scaled(&dry_right[i], in[i], gain[1]);
        add_scaled(&wet_left[i], in[i], gain[2]);
        add_scaled(&wet_right[i], in[i], gain[3]);
    }
    *saved = e;
}

static void mix(int gain, uint32_t in_out)
{
    const int16_t *in = WORK(in_out >> 16);
    int16_t *out = WORK(in_out);

    for (int i = 0; i < buffer.count / 2; i++)
        out[i] = clamp((out[i] * 0x7FFF + in[i] * gain + 0x4000) >> 15);
}

/* Softens the high tones of the reverb. book holds the factors for the two previous results. */
static void pole_filter(int flags, int gain, int16_t *state)
{
    const int16_t *old2 = book[0], *old1 = book[1];
    int16_t *data = WORK(buffer.in), *out = WORK(buffer.out);
    int prev2 = flags & A_INIT ? 0 : state[2], prev1 = flags & A_INIT ? 0 : state[3];
    int scaled[8];

    for (int i = 0; i < 8; i++)
        scaled[i] = (int16_t)((old1[i] * gain) >> 14);
    for (int left = (buffer.count + 15) & ~15; left > 0; left -= 16, data += 8, out += 8) {
        int in[8];

        for (int i = 0; i < 8; i++)
            in[i] = data[i];
        for (int i = 0; i < 8; i++) {
            int64_t sum = (int64_t)in[i] * gain + (int64_t)old2[i] * prev2 + (int64_t)old1[i] * prev1;

            for (int k = 0; k < i; k++)
                sum += scaled[i - 1 - k] * in[k];
            sum >>= 14;
            out[i] = sum < -32768 ? -32768 : sum > 32767 ? 32767 : sum;
        }
        prev2 = out[6];
        prev1 = out[7];
    }
    memcpy(state, out - 4, 8);
}

static void interleave(uint32_t left_right)
{
    const int16_t *left = WORK(left_right >> 16), *right = WORK(left_right);
    int16_t *out = WORK(buffer.out);

    for (int i = 0; i < buffer.count / 2; i++) {
        out[i * 2] = left[i];
        out[i * 2 + 1] = right[i];
    }
}

static void set_volume(int flags, uint32_t w0, uint32_t w1)
{
    int side = flags & A_LEFT ? 0 : 1;

    if (flags & A_AUX) {
        volume.dry = w0;
        volume.wet = w1;
    } else if (flags & A_VOL) {
        volume.start[side] = w0;
    } else {
        volume.target[side] = w0;
        volume.rate[side] = w1;
    }
}

static int room(uint32_t at, int size)
{
    int left = WORK_SIZE - (int)(at & (WORK_SIZE - 1));

    return size < left ? size : left;
}

void audio_run(const uint32_t *list, uint32_t bytes)
{
    for (const uint32_t *end = list + bytes / 4; list < end; list += 2) {
        uint32_t w0 = list[0], w1 = list[1];
        int flags = (w0 >> 16) & 0xFF;

        switch (w0 >> 24) {
        case ADPCM:      adpcm(flags, memory(w1)); break;
        case CLEARBUFF:  memset(WORK_BYTES(w0), 0, room(w0, w1 & 0xFFFF)); break;
        case ENVMIXER:   envelope_mixer(flags, memory(w1)); break;
        case LOADBUFF:   memcpy(WORK_BYTES(buffer.in), memory(w1), room(buffer.in, buffer.count)); break;
        case SAVEBUFF:   memcpy(memory(w1), WORK_BYTES(buffer.out), room(buffer.out, buffer.count)); break;
        case RESAMPLE:   resample(flags, w0 & 0xFFFF, memory(w1)); break;
        case SETVOL:     set_volume(flags, w0, w1); break;
        case DMEMMOVE:   memmove(WORK_BYTES(w1 >> 16), WORK_BYTES(w0), room(w1 >> 16, w1 & 0xFFFF)); break;
        case LOADADPCM:  memcpy(book, memory(w1), (w0 & 0xFFFF) < sizeof(book) ? (w0 & 0xFFFF) : sizeof(book)); break;
        case MIXER:      mix((int16_t)w0, w1); break;
        case INTERLEAVE: interleave(w1); break;
        case POLEF:      pole_filter(flags, w0 & 0xFFFF, memory(w1)); break;
        case SETLOOP:    loop_state = memory(w1); break;
        case SETBUFF:
            if (flags & A_AUX) {
                buffer.dry_right = w0;
                buffer.wet_left = w1 >> 16;
                buffer.wet_right = w1;
            } else {
                buffer.in = w0;
                buffer.out = w1 >> 16;
                buffer.count = w1;
            }
            break;
        default: /* SEGMENT and SPNOOP: nothing to do */
            break;
        }
    }
}
