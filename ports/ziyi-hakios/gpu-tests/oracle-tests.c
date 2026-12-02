/* Host-only arithmetic/readback validation, NOT Metal/GPU execution. */
#include "oracle.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    const uint32_t seed = 0x10203040, salt = 0x12345678;
    uint32_t words[Z_WORDS];
    unsigned checks = 0;
#define CHECK(x) do { assert(x); checks++; } while (0)
    CHECK(z_input(0, seed) == 0x10203040);
    CHECK(z_expected(0, seed, salt) == 0x73aa7437);
    CHECK(z_expected(1, seed, salt) == 0xc46e1c31);
    CHECK(z_expected(31, seed, salt) == 0x82cf13f1);
    CHECK(z_expected(256, seed, salt) == 0xcce6e437);
    CHECK(z_expected(0, 0x8e1749f9, 0xdeadbeef) == 0xf586437d);
    CHECK(z_expected(256, 0x8e1749f9, 0xdeadbeef) == 0x499e417d);
    for (unsigned i = 0; i < Z_WORDS; i++) words[i] = z_word(i, seed, salt);
    CHECK(z_bad_words(words, seed, salt) == 0);
    for (unsigned i = 0; i < Z_WORDS; i++) {
        words[i] ^= 1;
        CHECK(z_bad_words(words, seed, salt) == 1);
        words[i] ^= 1;
    }
    CHECK(z_bad_words(words, seed ^ 0x9e3779b9, salt) == Z_N);
    CHECK(z_bad_words(words, seed, salt ^ 0x1234) == Z_N);
    memset(words, 0, sizeof(words));
    CHECK(z_bad_words(words, seed, salt) > 0);
    memset(words, 0xa5, sizeof(words));
    CHECK(z_bad_words(words, seed, salt) > 0);
    for (unsigned i = 0; i < Z_N; i++) words[Z_GUARD + i] = z_input(i, seed);
    CHECK(z_bad_words(words, seed, salt) > 0); // A buffer copy is not computation.
    uint8_t pixels[Z_IMAGE_BYTES], color[4] = {0, 255, 0, 255};
    memset(pixels, 0xcd, sizeof(pixels));
    CHECK(z_bad_pixels(pixels, color, 0, 0) == Z_W * Z_H);
    for (unsigned y = 0; y < Z_H; y++) for (unsigned x = 0; x < Z_W; x++)
        memcpy(pixels + y * Z_BPR + x * 4, color, 4);
    CHECK(z_bad_pixels(pixels, color, 0, 0) == 0);
    for (unsigned y = 0; y < Z_H; y++) for (unsigned x = 0; x < Z_W; x++) {
        pixels[y * Z_BPR + x * 4] ^= 1;
        CHECK(z_bad_pixels(pixels, color, 0, 0) == 1);
        pixels[y * Z_BPR + x * 4] ^= 1;
    }
    for (unsigned y = 0; y < Z_H; y++) for (unsigned x = 0; x < Z_W; x++)
        for (unsigned c = 0; c < 4; c++)
            pixels[y * Z_BPR + x * 4 + c] = z_ci_input(x, c == 3 ? 3 : (c + 1) % 3);
    CHECK(z_bad_pixels(pixels, color, 1, 1) == 0);
    pixels[0] += 1;
    CHECK(z_bad_pixels(pixels, color, 1, 1) == 0);
    pixels[0] += 1;
    CHECK(z_bad_pixels(pixels, color, 1, 1) == 1);
    memset(pixels, 0, sizeof(pixels));
    CHECK(z_bad_pixels(pixels, color, 1, 1) == Z_W * Z_H);
    printf("HOST_ORACLE_PASS checks=%u gpu_executed=0\n", checks);
    return 0;
}
