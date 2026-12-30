/*
 * ps_math.h: arithmetic for the "paired singles" of the Wii's processor.
 *
 * Here a floating point register holds two numbers and every instruction works on both. psq_l
 * reads integers and converts them right away; how is set in a GQR register. ps_math_init sets
 * GQR7 to signed 16 bits, GQR6 to unsigned 16 bits divided by 65536, and GQR5 to an
 * unsigned byte. When storing, the processor itself limits to 0 and 255.
 */
#ifndef PS_MATH_H
#define PS_MATH_H

static inline void ps_math_init(void)
{
    __asm__ volatile("mtspr 919, %0\n mtspr 918, %1\n mtspr 917, %2" ::"r"(0x00070007), "r"(0x10051005),
                     "r"(0x00040004));
}

#include <stdint.h>

#ifdef MISALIGNED /* checking version, see the Makefile */
#define PS_CHECK(p) do { if ((uintptr_t)(p) & 3) __builtin_trap(); } while (0)
#else
#define PS_CHECK(p) ((void)0)
#endif

#define PS_CLOBBERS "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "fr8", "fr9", "fr10", \
                    "fr11", "fr12", "fr13", "ctr", "memory"

/* out = a x b. out may be the same matrix as a or b. */
static inline void ps_multiply(float out[4][4], const float a[4][4], const float b[4][4])
{
    __asm__ volatile(
        "psq_l 0, 0(%[b]), 0, 0\n psq_l 1, 8(%[b]), 0, 0\n"
        "psq_l 2, 16(%[b]), 0, 0\n psq_l 3, 24(%[b]), 0, 0\n"
        "psq_l 4, 32(%[b]), 0, 0\n psq_l 5, 40(%[b]), 0, 0\n"
        "psq_l 6, 48(%[b]), 0, 0\n psq_l 7, 56(%[b]), 0, 0\n"
        "mtctr %[rows]\n"
        "1: psq_l 9, 0(%[a]), 0, 0\n psq_l 10, 8(%[a]), 0, 0\n"
        "ps_muls0 12, 0, 9\n ps_muls0 13, 1, 9\n"
        "ps_madds1 12, 2, 9, 12\n ps_madds1 13, 3, 9, 13\n"
        "ps_madds0 12, 4, 10, 12\n ps_madds0 13, 5, 10, 13\n"
        "ps_madds1 12, 6, 10, 12\n ps_madds1 13, 7, 10, 13\n"
        "addi %[a], %[a], 16\n"
        "psq_st 12, 0(%[out]), 0, 0\n psq_st 13, 8(%[out]), 0, 0\n"
        "addi %[out], %[out], 16\n bdnz 1b\n"
        : [out] "+b"(out), [a] "+b"(a) : [b] "b"(b), [rows] "r"(4) : PS_CLOBBERS);
}

/* N64 matrix (16 whole parts, then 16 fractions) to ordinary numbers. */
static inline void ps_read_matrix(float out[4][4], const void *in)
{
    PS_CHECK(in);
    __asm__ volatile(
        "mtctr %[n]\n"
        "1: psq_l 0, 0(%[in]), 0, 7\n psq_l 1, 32(%[in]), 0, 6\n"
        "addi %[in], %[in], 4\n ps_add 0, 0, 1\n"
        "psq_st 0, 0(%[out]), 0, 0\n addi %[out], %[out], 8\n bdnz 1b\n"
        : [out] "+b"(out), [in] "+b"(in) : [n] "r"(8) : "fr0", "fr1", "ctr", "memory");
}

/*
 * Transforms vertices. In: N64 vertices of 16 bytes. Out: x, y, z, w, s, t and 8 bytes free,
 * so 32 bytes per point. edges receives w - x, w - y, w + x, w + y per point: if one is negative,
 * the point is outside that side of the screen. count must be at least 1.
 */
static inline void ps_transform(void *out, float edges[][4], const void *in, int count, const float m[4][4],
                                const float texture_scale[2])
{
    PS_CHECK(in);
    __asm__ volatile(
        "psq_l 0, 0(%[m]), 0, 0\n psq_l 1, 8(%[m]), 0, 0\n"
        "psq_l 2, 16(%[m]), 0, 0\n psq_l 3, 24(%[m]), 0, 0\n"
        "psq_l 4, 32(%[m]), 0, 0\n psq_l 5, 40(%[m]), 0, 0\n"
        "psq_l 6, 48(%[m]), 0, 0\n psq_l 7, 56(%[m]), 0, 0\n"
        "psq_l 8, 0(%[scale]), 0, 0\n mtctr %[count]\n"
        "1: psq_l 9, 0(%[in]), 0, 7\n psq_l 10, 4(%[in]), 1, 7\n"
        "psq_l 11, 8(%[in]), 0, 7\n addi %[in], %[in], 16\n"
        "ps_madds0 12, 0, 9, 6\n ps_madds0 13, 1, 9, 7\n ps_mul 11, 11, 8\n"
        "ps_madds1 12, 2, 9, 12\n ps_madds1 13, 3, 9, 13\n psq_st 11, 16(%[out]), 0, 0\n"
        "ps_madds0 12, 4, 10, 12\n ps_madds0 13, 5, 10, 13\n"
        "ps_merge11 11, 13, 13\n"
        "psq_st 12, 0(%[out]), 0, 0\n ps_sub 10, 11, 12\n ps_add 9, 11, 12\n"
        "psq_st 13, 8(%[out]), 0, 0\n addi %[out], %[out], 32\n"
        "psq_st 10, 0(%[edges]), 0, 0\n psq_st 9, 8(%[edges]), 0, 0\n"
        "addi %[edges], %[edges], 16\n bdnz 1b\n"
        : [out] "+b"(out), [in] "+b"(in), [edges] "+b"(edges)
        : [m] "b"(m), [scale] "b"(texture_scale), [count] "r"(count) : PS_CLOBBERS);
}

/*
 * Turns a number into a byte, limited to 0 to 255. It goes through its own place in memory:
 * a real Wii crashes if psq_st writes to an address that is not a multiple of 4 (Dolphin does not).
 */
static inline uint8_t ps_to_byte(float value)
{
    uint8_t place[4] __attribute__((aligned(4)));

    __asm__("psq_st %1, 0(%2), 1, 5" : "=m"(place) : "f"(value), "b"(place));
    return place[0];
}

#endif
