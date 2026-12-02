#include "oracle.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    uint8_t buffer[TRI_BUFFER_BYTES];
    const unsigned counts[] = {0, 1152, 512};
    for (unsigned pass = 0; pass < 3; ++pass) {
        memset(buffer, 0xcd, sizeof(buffer));
        for (unsigned y = 0; y < TRI_H; ++y) for (unsigned x = 0; x < TRI_W; ++x) {
            /* Independent barycentric/half-plane oracle in float screen space. */
            const float radius = pass == 1 ? 24.0f : 16.0f;
            const float px = x + 0.5f, py = y + 0.5f;
            const float w2 = (32.0f + radius - py) / (2.0f * radius);
            const float w1 = (px - 32.0f + radius - radius * w2) / (2.0f * radius);
            const float w0 = 1.0f - w1 - w2;
            int inside = pass && w0 > 0 && w1 > 0 && w2 > 0;
            assert(inside == tri_inside(pass, x, y));
            uint8_t *p = buffer + TRI_GUARD + y * TRI_ROW + x * 4;
            p[0] = inside && pass == 2 ? 255 : 0;
            p[1] = inside && pass == 1 ? 255 : 0;
            p[2] = inside ? 128 : 0; p[3] = 255;
        }
        TriResult r = tri_check(buffer, pass);
        assert(!r.wrong && !r.guards && r.inside == counts[pass] && r.outside == 4096 - counts[pass]);
        buffer[TRI_GUARD] ^= 1;
        assert(tri_check(buffer, pass).wrong == 1);
        buffer[TRI_GUARD] ^= 1;
        buffer[0] = buffer[TRI_BUFFER_BYTES - 1] = 0;
        assert(tri_check(buffer, pass).guards == 2);
        if (pass) {
            memset(buffer, 0, sizeof(buffer));
            for (unsigned i = 0; i < TRI_W * TRI_H; ++i) buffer[TRI_GUARD + 4 * i + 3] = 255;
            assert(tri_check(buffer, pass).wrong == counts[pass]); /* clear-only is NOT a triangle */
        }
        printf("PASS oracle pass=%u inside=%u outside=%u; corruption/guard/clear-only rejection\n",
               pass, r.inside, r.outside);
    }
    assert(sizeof(TriVertex) == 16);
    puts("PASS host oracle (comparison logic only, not GPU execution)");
    return 0;
}
