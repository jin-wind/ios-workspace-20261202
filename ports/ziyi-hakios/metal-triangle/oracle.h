/* CPU comparison only. Never uploads expected pixels to a Metal resource. */
#ifndef ZIYI_TRIANGLE_ORACLE_H
#define ZIYI_TRIANGLE_ORACLE_H
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

enum { TRI_W = 64, TRI_H = 64, TRI_ROW = 256, TRI_BYTES = 16384,
       TRI_GUARD = 256, TRI_BUFFER_BYTES = TRI_BYTES + 2 * TRI_GUARD };
typedef struct { float x, y, u, v; } TriVertex;
typedef struct { unsigned inside, outside, wrong, guards; uint32_t fnv; } TriResult;

static inline void tri_vertices(unsigned pass, TriVertex vertices[3])
{
    const float radius = pass == 1 ? 0.75f : 0.5f;
    const float u = pass == 1 ? 0.0f : 1.0f, v = 1.0f - u;
    vertices[0] = (TriVertex){-radius, -radius, u, v};
    vertices[1] = (TriVertex){ radius, -radius, u, v};
    vertices[2] = (TriVertex){ 0.0f,    radius, u, v};
}

static inline int tri_inside(unsigned pass, unsigned x, unsigned y)
{
    if (!pass) return 0;
    const int radius = pass == 1 ? 24 : 16;
    const int yc = 2 * (int)y + 1, xc = 2 * (int)x + 1;
    /* Metal top-left viewport: vertices (32-r,32+r),(32+r,32+r),(32,32-r).
       All comparisons are at pixel centers; NO center lies on these edges. */
    return yc > 64 - 2 * radius && yc < 64 + 2 * radius &&
           2 * abs(xc - 64) < yc - (64 - 2 * radius);
}

static inline void tri_expected(unsigned pass, unsigned x, unsigned y, uint8_t p[4])
{
    p[0] = p[1] = p[2] = 0; p[3] = 255;
    if (tri_inside(pass, x, y)) {
        p[0] = pass == 1 ? 0 : 255; p[1] = pass == 1 ? 255 : 0; p[2] = 128;
    }
}

static inline uint32_t tri_fnv(const void *bytes, size_t length)
{
    const uint8_t *p = bytes;
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < length; ++i) h = (h ^ p[i]) * 16777619u;
    return h;
}

static inline TriResult tri_check(const uint8_t *buffer, unsigned pass)
{
    TriResult r = {0};
    const uint8_t *image = buffer + TRI_GUARD;
    for (unsigned y = 0; y < TRI_H; ++y) for (unsigned x = 0; x < TRI_W; ++x) {
        const uint8_t *p = image + y * TRI_ROW + x * 4;
        uint8_t want[4]; tri_expected(pass, x, y, want);
        const int inside = tri_inside(pass, x, y);
        const int ok = p[0] == want[0] && p[1] == want[1] && p[3] == 255 &&
            abs((int)p[2] - (int)want[2]) <= (inside ? 1 : 0);
        r.wrong += !ok;
        r.inside += ok && inside;
        r.outside += ok && !inside;
    }
    for (unsigned i = 0; i < TRI_GUARD; ++i)
        r.guards += (buffer[i] != 0xcd) + (buffer[TRI_GUARD + TRI_BYTES + i] != 0xcd);
    r.fnv = tri_fnv(image, TRI_BYTES);
    return r;
}
#endif
