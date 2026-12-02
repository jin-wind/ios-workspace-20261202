/* Host-only arithmetic/table/ABI tests. No device access and no image pixels. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ziyi_capture_helpers.h"
#include "hakios.camera.h"

_Static_assert(sizeof(struct hakios_camera_frame) == 120, "RWFRAME1 ABI");
_Static_assert(offsetof(struct hakios_camera_frame, sequence) == 40, "RWFRAME1 alignment");
_Static_assert(offsetof(struct hakios_camera_frame, time) == 48, "RWFRAME1 timestamp");
_Static_assert(offsetof(struct hakios_camera_frame, sensor) == 92, "RWFRAME1 sensor");
_Static_assert(sizeof(struct hakios_camera_command) == 24, "write-command ABI");

struct entry { enum zc_block block; uint32_t offset, value, us; };
struct log { struct entry e[200]; unsigned n, fail_at; };
static int record(void *cookie, enum zc_block b, uint32_t off, uint32_t v, uint32_t us)
{
    struct log *l = cookie;
    if (l->fail_at && l->n + 1 == l->fail_at) return -99;
    assert(l->n < 200);
    assert(!(off & 3));
    assert(off < (b == ZC_PHY ? 0x2000u : b == ZC_CSID ? 0x1000u : 0x2200u));
    l->e[l->n++] = (struct entry){b, off, v, us};
    return 0;
}

static void test_phy(void)
{
    assert(zc_cphy211_rate_index(0) == ZC_INVALID);
    assert(zc_cphy211_rate_index(UINT64_MAX) == ZC_INVALID);
    for (unsigned i = 0; i < 17; ++i) {
        uint64_t low = i ? zc_phy211_rates[i-1].bits_per_trio + 1 : 1;
        int wanted = i == 7 ? ZC_SOURCE_HOLE : (int)i;
        assert(zc_cphy211_rate_index(low) == wanted);
        assert(zc_cphy211_rate_index(zc_phy211_rates[i].bits_per_trio) == wanted);
    }
    struct log l = {0};
    /* 3.1488 Gb/s is a HOST TEST INPUT, not a measured IMX766 lane rate. */
    assert(zc_cphy211_emit(record, &l, 3, 0x210, 41, UINT64_C(3148800000)) == 0);
    assert(zc_cphy211_rate_index(UINT64_C(3148800000)) == 6);
    assert(l.e[0].offset == 0x1014 && l.e[0].value == 0);
    assert(l.e[1].offset == 0x1000 && l.e[1].value == 1 && l.e[1].us == 1);
    assert(l.e[2].offset == 0x1014 && l.e[2].value == 0x2a);
    assert(l.e[5].offset == 0x101c && l.e[5].value == 0x7a);
    unsigned low = 0, high = 0, common108c = 0;
    for (unsigned i = 0; i < l.n; ++i) {
        assert(l.e[i].offset != 0); /* no implicit missing source entry */
        if (l.e[i].offset == 0x20c || l.e[i].offset == 0x60c || l.e[i].offset == 0xa0c) {
            ++low; assert(l.e[i].value == 41);
        }
        if (l.e[i].offset == 0x208 || l.e[i].offset == 0x608 || l.e[i].offset == 0xa08) {
            ++high; assert(l.e[i].value == 0);
        }
        if (l.e[i].offset == 0x108c) ++common108c;
    }
    assert(low == 3 && high == 3 && common108c == 1);
    assert(l.e[l.n-2].offset == 0x1054 && l.e[l.n-2].us == 100);
    assert(l.e[l.n-1].offset == 0x1000 && l.e[l.n-1].value == 14 && l.e[l.n-1].us == 3048);
    unsigned writes = l.n;
    for (unsigned i = 1; i <= writes; ++i) {
        struct log failed = {.fail_at = i};
        assert(zc_cphy211_emit(record, &failed, 3, 0x210, 41, UINT64_C(3148800000)) == -99);
        assert(failed.n == i-1);
    }
    struct log invalid = {0};
    assert(zc_cphy211_emit(record, &invalid, 3, 0x210, 41, UINT64_C(3800000000)) == ZC_SOURCE_HOLE);
    assert(zc_cphy211_emit(record, &invalid, 3, 0x220, 41, 1) == ZC_INVALID);
    assert(zc_cphy211_emit(record, &invalid, 3, 0x310, 41, 1) == ZC_INVALID);
    assert(zc_cphy211_emit(record, &invalid, 0, 0, 41, 1) == ZC_INVALID);
    assert(zc_cphy211_emit(record, &invalid, 4, 0x3210, 41, 1) == ZC_INVALID);
    assert(zc_cphy211_emit(record, &invalid, 3, 0x210, 0, 1) == ZC_INVALID);
    assert(zc_cphy211_emit(NULL, &invalid, 3, 0x210, 41, 1) == ZC_INVALID);
    assert(invalid.n == 0);
    printf("PHY: 17 rate boundaries; %u ordered writes; %u abort points; source-hole rejection PASS\n", writes, writes);
}

static void test_raw10(void)
{
    struct zc_raw10_layout p;
    const uint32_t dimensions[][2] = {{8192,6144},{4096,3072},{4096,2304},
        {2048,1536},{4096,2304},{1920,1080},{1280,720}};
    for (unsigned i = 0; i < 7; ++i) {
        uint32_t w = dimensions[i][0], h = dimensions[i][1];
        assert(zc_raw10_layout_make(&p,w,h,0x40000000,128u*1024u*1024u,1,3,0x210,0) == 0);
        assert(p.rx_cfg0 == 0x01102102 && p.rx_cfg1 == 0x41);
        assert(p.rdi_cfg0 == 0xc02b2004 && p.rdi_cfg1 == 2);
        assert(p.wm_cfg == 0x10001 && p.wm_size == 0xffff && p.wm_packer == 0);
        assert(p.stride == w*5/4 && p.frame_incr == p.stride*h);
    }
    assert(zc_raw10_layout_make(&p,2048,1536,0x40000000,3932160,4,3,0x210,0) == 0);
    assert(p.rx_cfg0 == 0x01402102); /* must not mask PHY4 to PHY0 */
    assert(p.payload_bytes == 3932160 && p.allocation_bytes == 3932160);
    struct log l = {0};
    assert(zc_csid570_rdi0_emit(record, &l, &p) == 0);
    assert(l.n == 12 && l.e[0].value == 0x402b2004 && l.e[11].value == 0xc02b2004);
    for (unsigned i = 0; i < l.n; ++i) assert(l.e[i].offset != ZC_CSID_RDI0_CTRL_ADDR);
    l.n = 0;
    /* Arbitrary request HFR inputs to prove pass-through, not camera validation. */
    struct zc_hfr hfr = {3, 5, 7, 0x21};
    assert(zc_vfe570_wm0_emit(record, &l, &p, &hfr) == 0);
    assert(l.n == 12 && l.e[0].offset == 0x1c00 && l.e[0].value == 0);
    assert(l.e[5].offset == 0x1c04 && l.e[5].value == p.iova);
    assert(l.e[7].offset == 0x1c3c && l.e[7].value == 0x21);
    for (unsigned i = 1; i < l.n; ++i) assert(l.e[i].offset != ZC_WM0_CFG);
    hfr.subsample_period = 4; l.n = 0;
    assert(zc_vfe570_wm0_emit(record, &l, &p, &hfr) == ZC_INVALID && !l.n);
    assert(zc_raw10_completion_clean(&p,0x10,0,0,0,0,p.payload_bytes));
    assert(!zc_raw10_completion_clean(&p,1,0,0,0,0,p.payload_bytes)); /* RUP != DONE */
    assert(!zc_raw10_completion_clean(&p,0x10,0,0,0,0,p.payload_bytes-1));
    assert(!zc_raw10_completion_clean(&p,0x80000010,0,0,0,0,p.payload_bytes));
    assert(!zc_raw10_completion_clean(&p,0x10,1,0,0,0,p.payload_bytes));
    assert(!zc_raw10_completion_clean(&p,0x10,0,0x100,0,0,p.payload_bytes));
    assert(!zc_raw10_completion_clean(&p,0x10,0,0,1u<<19,0,p.payload_bytes));
    assert(!zc_raw10_completion_clean(&p,0x10,0,0,0,4,p.payload_bytes));
    assert(zc_raw10_layout_make(&p,2048,1536,0x40000000,3932159,1,3,0x210,0) == ZC_INVALID);
    assert(zc_raw10_layout_make(&p,2048,1536,UINT64_C(0x100000000),3932160,1,3,0x210,0) == ZC_INVALID);
    assert(zc_raw10_layout_make(&p,2048,1536,0x40000001,3932160,1,3,0x210,0) == ZC_INVALID);
    assert(zc_raw10_layout_make(&p,2048,1536,0xdffff000,3932160,1,3,0x210,0) == ZC_INVALID);
    assert(zc_raw10_layout_make(&p,2048,1536,0x40000000,3932160,1,3,0x210,4) == ZC_INVALID);
    assert(zc_raw10_layout_make(&p,4,1,0x40000000,4096,1,3,0x210,0) == ZC_INVALID); /* padding */
    assert(zc_raw10_layout_make(&p,2049,1,0x40000000,4096,1,3,0x210,0) == ZC_INVALID);
    puts("RAW10: 7 mode geometries, PHY4, bounded IOVA, staged writes, DONE/error gates, RWFRAME1 ABI PASS");
}

int main(void)
{
    assert(ZC_CSID_RX_IRQ_STATUS_ADDR == 0x20 && ZC_CSID_RDI0_CFG0_ADDR == 0x200);
    assert(ZC_WM0_IMAGE_ADDR == 0x1c04 && ZC_WM0_FRAME_INCR == 0x1c08);
    assert(ZC_BUS_IRQ0_STATUS_REG_OFFSET == 0x1a28 && ZC_BUS_WM0_DONE == 16);
    assert(ZC_IFE_DT_STREAM_MASK == 0x440);
    assert(ZC_CSID_RX_CAPTURE_RAW10_VC0 == (1u | (0x2bu << 4) | 4u | (0x2bu << 20)));
    test_phy();
    test_raw10();
    puts("HOST CONTRACTS ONLY: no hardware, no frame generation/capture.");
    return 0;
}
