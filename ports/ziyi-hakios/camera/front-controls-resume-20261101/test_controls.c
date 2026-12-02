#include "gd2_controls.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "public_gain_oracle.inc"

#define MODEL GD2_MODEL_GD2_SOURCE_STUDY
#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); \
} } while (0)
static unsigned groups;
static void pass(const char *name) { ++groups; printf("HOST OK %s\n", name); }

static struct gd2_plan plan(uint32_t cit, uint32_t gain, uint32_t fll)
{
    const struct gd2_request request = {cit, gain, fll};
    struct gd2_plan result;
    CHECK(gd2_plan_exposure(MODEL, &request, &result) == 0);
    return result;
}

static struct gd2_readback matched(const struct gd2_plan *p)
{
    struct gd2_readback r = {0};
    r.valid_mask = GD2_READ_ALL;
    r.cit_lines = p->cit_lines;
    r.frame_lines = p->frame_lines;
    r.analog_code = p->analog.code;
    return r;
}

int main(void)
{
    struct gd2_plan p, before;
    struct gd2_gain g, old_gain;
    struct gd2_readback r;
    uint32_t decoded;
    CHECK(GD2_NATIVE_VERIFIED == 0);
    memset(&p, 0xa5, sizeof p); memcpy(&before, &p, sizeof p);
    memset(&g, 0x5a, sizeof g); memcpy(&old_gain, &g, sizeof g);
    decoded = 123;
    CHECK(gd2_plan_exposure(GD2_MODEL_UNKNOWN, NULL, &p) == ENOTSUP);
    CHECK(gd2_gain_encode(GD2_MODEL_UNKNOWN, 1024, &g) == ENOTSUP);
    CHECK(gd2_gain_decode(GD2_MODEL_UNKNOWN, 32, &decoded) == ENOTSUP);
    CHECK(gd2_check_readback(GD2_MODEL_UNKNOWN, NULL, NULL) == ENOTSUP);
    CHECK(gd2_plan_exposure((enum gd2_model)99, NULL, &p) == ENOTSUP);
    CHECK(memcmp(&p, &before, sizeof p) == 0);
    CHECK(memcmp(&g, &old_gain, sizeof g) == 0 && decoded == 123);
    pass("unknown/default/unsupported models fail closed without output changes");

    CHECK(gd2_gain_encode(MODEL, 1024, NULL) == EINVAL);
    CHECK(gd2_gain_decode(MODEL, 32, NULL) == EINVAL);
    CHECK(gd2_plan_exposure(MODEL, NULL, &p) == EINVAL);
    CHECK(gd2_plan_exposure(MODEL, &(struct gd2_request){256, 1024, 0}, NULL) == EINVAL);
    CHECK(gd2_check_readback(MODEL, NULL, NULL) == EINVAL);
    CHECK(memcmp(&p, &before, sizeof p) == 0);
    pass("null arguments rejected");

    const struct { uint32_t input; uint16_t code; uint32_t actual, flags; } gains[] = {
        {0, 32, 1024, GD2_GAIN_CLAMPED}, {1023, 32, 1024, GD2_GAIN_CLAMPED},
        {1024, 32, 1024, 0}, {1025, 32, 1024, GD2_GAIN_QUANTIZED},
        {1055, 32, 1024, GD2_GAIN_QUANTIZED}, {1056, 33, 1056, 0},
        {2048, 64, 2048, 0}, {8192, 256, 8192, 0},
        {16383, 511, 16352, GD2_GAIN_QUANTIZED}, {16384, 512, 16384, 0},
        {16385, 512, 16384, GD2_GAIN_CLAMPED}, {UINT32_MAX, 512, 16384, GD2_GAIN_CLAMPED}
    };
    for (size_t i = 0; i < sizeof gains / sizeof gains[0]; ++i) {
        CHECK(gd2_gain_encode(MODEL, gains[i].input, &g) == 0);
        CHECK(g.code == gains[i].code && g.actual_q10 == gains[i].actual);
        CHECK(g.adjustments == gains[i].flags);
    }
    pass("gain bounds, 1/32x quantization, saturation, UINT32_MAX");

    for (uint32_t q = 1024; q <= 16384; ++q) {
        CHECK(gd2_gain_encode(MODEL, q, &g) == 0);
        CHECK(g.code == gain2reg(NULL, q));  /* exact retained primary-source oracle */
        CHECK(g.actual_q10 <= q && q - g.actual_q10 < 32);
    }
    pass("all 15361 in-range Q10 inputs match official GD2 gain2reg");

    for (uint16_t code = 32; code <= 512; ++code) {
        CHECK(gd2_gain_decode(MODEL, code, &decoded) == 0);
        CHECK(gd2_gain_encode(MODEL, decoded, &g) == 0);
        CHECK(g.code == code && g.adjustments == 0);
    }
    pass("all 481 valid register codes round-trip");

    const uint16_t invalid[] = {0, 1, 31, 513, UINT16_MAX};
    for (size_t i = 0; i < sizeof invalid / sizeof invalid[0]; ++i) {
        decoded = 0xdeadbeef;
        CHECK(gd2_gain_decode(MODEL, invalid[i], &decoded) == ERANGE);
        CHECK(decoded == 0xdeadbeef);
    }
    pass("invalid readback codes stay unknown, never clipped into a valid gain");

    p = plan(256, 1024, 0);
    CHECK(p.cit_lines == 256 && p.frame_lines == 1654 && p.analog.code == 32 && p.adjustments == 0);
    p = plan(1634, 1024, 0); CHECK(p.frame_lines == 1654 && p.cit_lines == 1634);
    p = plan(1635, 1024, 0); CHECK(p.frame_lines == 1655 && p.cit_lines == 1635);
    p = plan(10000, 1024, 0); CHECK(p.frame_lines == 10020 && p.cit_lines == 10000);
    pass("automatic FLL uses exact ziyi margin20 and minimum1654");

    p = plan(1635, 1024, 1654);
    CHECK(p.frame_lines == 1654 && p.cit_lines == 1634 && p.adjustments == GD2_CIT_FIT_FRAME);
    p = plan(1980, 1024, 2000); CHECK(p.cit_lines == 1980 && p.adjustments == 0);
    p = plan(1981, 1024, 2000); CHECK(p.cit_lines == 1980 && p.adjustments == GD2_CIT_FIT_FRAME);
    pass("explicit fixed FLL clips CIT, does not silently change cadence");

    p = plan(0, 1024, 0); CHECK(p.cit_lines == 6 && p.adjustments == GD2_CIT_CLAMPED);
    p = plan(6, 1024, 0); CHECK(p.cit_lines == 6 && p.adjustments == 0);
    p = plan(UINT32_MAX, UINT32_MAX, 0);
    CHECK(p.cit_lines == 65515 && p.frame_lines == 65535 && p.analog.code == 512);
    CHECK(p.adjustments == (GD2_CIT_CLAMPED | GD2_GAIN_CLAMPED));
    p = plan(256, 1024, 1); CHECK(p.frame_lines == 1654 && p.adjustments == GD2_FLL_CLAMPED);
    p = plan(256, 1024, UINT32_MAX); CHECK(p.frame_lines == 65535 && p.adjustments == GD2_FLL_CLAMPED);
    pass("CIT/FLL extrema and overflow-safe narrowing");

    p = plan(256, 2048, 1654);
    const uint16_t addr[] = {0x0104, 0x0340, 0x0202, 0x0204, 0x0104};
    const uint16_t values[] = {1, 1654, 256, 64, 0};
    const uint8_t widths[] = {1, 2, 2, 2, 1};
    for (unsigned i = 0; i < GD2_WRITE_COUNT; ++i) {
        CHECK(p.writes[i].address == addr[i] && p.writes[i].value == values[i]);
        CHECK(p.writes[i].address_bytes == 2 && p.writes[i].data_bytes == widths[i]);
    }
    pass("group-hold8 -> FLL16 -> CIT16 -> again16 -> release8 recipe");

    r = matched(&p);
    CHECK(gd2_check_readback(MODEL, &p, &r) == 0);
    r.cit_lines++; CHECK(gd2_check_readback(MODEL, &p, &r) == EIO);
    r = matched(&p); r.frame_lines++; CHECK(gd2_check_readback(MODEL, &p, &r) == EIO);
    r = matched(&p); r.analog_code++; CHECK(gd2_check_readback(MODEL, &p, &r) == EIO);
    r = matched(&p); r.analog_code = 0; CHECK(gd2_check_readback(MODEL, &p, &r) == EIO);
    r = matched(&p); r.group_hold = 1; CHECK(gd2_check_readback(MODEL, &p, &r) == EIO);
    pass("synthetic register agreement only; each mismatch and unreleased hold rejected");

    for (unsigned bit = 0; bit < 6; ++bit) {
        r = matched(&p); r.valid_mask &= ~(1u << bit);
        CHECK(gd2_check_readback(MODEL, &p, &r) == EIO);
    }
    r = matched(&p); r.io_error = EIO; CHECK(gd2_check_readback(MODEL, &p, &r) == EIO);
    r.io_error = -1; CHECK(gd2_check_readback(MODEL, &p, &r) == EIO);
    pass("missing reads and any I/O failure cannot turn ACK or zero-fill into success");

    r = matched(&p); r.cit_shift = 0x0700; CHECK(gd2_check_readback(MODEL, &p, &r) == ENOTSUP);
    r = matched(&p); r.fll_shift = 1; CHECK(gd2_check_readback(MODEL, &p, &r) == ENOTSUP);
    pass("long-exposure/unknown shift state unsupported");

    r = matched(&p); p.analog.actual_q10++; CHECK(gd2_check_readback(MODEL, &p, &r) == EINVAL);
    p = plan(256, 1024, 0); p.frame_lines = 0; CHECK(gd2_check_readback(MODEL, &p, &r) == EINVAL);
    p = plan(256, 1024, 0); p.cit_lines = 1654; CHECK(gd2_check_readback(MODEL, &p, &r) == EINVAL);
    p = plan(256, 1024, 0); p.analog.code = 0; CHECK(gd2_check_readback(MODEL, &p, &r) == EINVAL);
    pass("malformed expected values rejected");

    const uint32_t lines[] = {0, 6, 256, 1634, 1635, 65515, UINT32_MAX};
    const uint32_t frames[] = {0, 1, 1654, 2000, 65535, UINT32_MAX};
    for (size_t i = 0; i < sizeof lines / sizeof lines[0]; ++i) {
        for (size_t j = 0; j < sizeof frames / sizeof frames[0]; ++j) {
            p = plan(lines[i], UINT32_MAX, frames[j]);
            CHECK(p.frame_lines >= GD2_FLL_MIN && p.cit_lines >= GD2_CIT_MIN);
            CHECK((uint32_t)p.cit_lines + GD2_CIT_MARGIN <= p.frame_lines);
            r = matched(&p); CHECK(gd2_check_readback(MODEL, &p, &r) == 0);
        }
    }
    pass("42 boundary-pair invariants and synthetic plan/readback consistency");
    printf("{\"host_groups_passed\":%u,\"public_oracle_inputs\":15361,"
           "\"valid_code_roundtrips\":481,\"native_verified\":false}\n", groups);
    return 0;
}
