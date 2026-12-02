/* CPU references ONLY: callers must never copy these into GPU output resources. */
#ifndef ZIYI_METAL_ORACLE_H
#define ZIYI_METAL_ORACLE_H
#include <stddef.h>
#include <stdint.h>

enum { Z_N = 257, Z_GUARD = 8, Z_WORDS = Z_N + 2 * Z_GUARD,
       Z_W = 16, Z_H = 16, Z_BPR = 256, Z_IMAGE_BYTES = Z_H * Z_BPR };
#define Z_POISON UINT32_C(0xa5a5a5a5)

static inline uint32_t z_input(unsigned i, uint32_t seed)
{
    return (seed + i * UINT32_C(747796405)) ^ (i << 16);
}
static inline uint32_t z_expected(unsigned i, uint32_t seed, uint32_t salt)
{
    return ((z_input(i, seed) ^ salt) * UINT32_C(1664525) + UINT32_C(1013904223))
           ^ (i * UINT32_C(2654435769));
}
static inline uint32_t z_word(unsigned i, uint32_t seed, uint32_t salt)
{
    return i < Z_GUARD || i >= Z_GUARD + Z_N ? Z_POISON : z_expected(i - Z_GUARD, seed, salt);
}
static inline unsigned z_bad_words(const uint32_t *got, uint32_t seed, uint32_t salt)
{
    unsigned bad = 0;
    for (unsigned i = 0; i < Z_WORDS; i++) bad += got[i] != z_word(i, seed, salt);
    return bad;
}
static inline uint8_t z_ci_input(unsigned x, unsigned c)
{
    // Y-invariant deliberately: this is not an origin/vertical-flip test.
    return c == 3 ? 255 : (uint8_t)(17 + x * (13 + c * 4) + c * 53);
}
static inline unsigned z_bad_pixels(const uint8_t *got, const uint8_t color[4], int ci, int tolerance)
{
    unsigned bad = 0;
    for (unsigned y = 0; y < Z_H; y++) for (unsigned x = 0; x < Z_W; x++) {
        int pixel_bad = 0;
        for (unsigned c = 0; c < 4; c++) {
            int want = ci ? z_ci_input(x, c == 3 ? 3 : (c + 1) % 3) : color[c];
            int delta = (int)got[y * Z_BPR + x * 4 + c] - want;
            pixel_bad |= delta < -tolerance || delta > tolerance;
        }
        bad += pixel_bad;
    }
    return bad;
}
static inline uint32_t z_fnv(const void *ptr, size_t n)
{
    const uint8_t *p = ptr;
    uint32_t h = UINT32_C(2166136261);
    while (n--) { h ^= *p++; h *= UINT32_C(16777619); }
    return h;
}
#endif
