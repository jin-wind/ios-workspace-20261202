/* SPDX-License-Identifier: GPL-2.0-only
 * Source-derived, freestanding building blocks; NOT a registered/running driver.
 * MiCode pin, tables and source links: ziyi_*_regs.h and IMPLEMENTATION.txt.
 * No MMIO, allocator, power, clock, I2C, SMMU or phone access lives here.
 */
#ifndef ZIYI_CAPTURE_HELPERS_H
#define ZIYI_CAPTURE_HELPERS_H
#include <stddef.h>
#include <stdint.h>
#include "ziyi_csiphy211_tables.h"
#include "ziyi_lite570_regs.h"

enum zc_result { ZC_OK = 0, ZC_INVALID = -1, ZC_SOURCE_HOLE = -2 };
enum zc_block { ZC_PHY, ZC_CSID, ZC_VFE };
/* Consumer must issue an ordered 32-bit register write, then delay >= delay_us.
 * Return nonzero to stop immediately. This may instead record an inert plan.
 * The caller owns lifecycle/rollback and must not arm DMA on an error. */
typedef int (*zc_emit_fn)(void *, enum zc_block, uint32_t, uint32_t, uint32_t);

static inline int
zc_cphy211_rate_index(uint64_t bits_per_trio)
{
    if (!bits_per_trio) return ZC_INVALID;
    for (unsigned i = 0; i < 17; ++i) {
        if (bits_per_trio <= zc_phy211_rates[i].bits_per_trio) {
            /* Official 3.876 Gbit/s row has one missing initializer; never
             * execute its implicit offset-0 write or silently invent a fix. */
            for (unsigned j = 0; j < 3; ++j)
                if (zc_phy211_rates[i].initialized[j] != 8)
                    return ZC_SOURCE_HOLE;
            return (int)i;
        }
    }
    return ZC_INVALID; /* Do not extrapolate beyond the last source row. */
}

static inline int
zc_phy211_emit_table(zc_emit_fn emit, void *cookie,
                    const struct zc_phy211_reg *r, size_t n,
                    uint16_t settle_count, uint32_t lane_enable)
{
    for (size_t i = 0; i < n; ++i) {
        uint32_t v = r[i].value;
        switch (r[i].kind) {
        case ZC_CSIPHY_DEFAULT_PARAMS: break;
        case ZC_CSIPHY_LANE_ENABLE: v = lane_enable; break;
        case ZC_CSIPHY_SETTLE_CNT_LOWER_BYTE: v = settle_count & 255u; break;
        case ZC_CSIPHY_SETTLE_CNT_HIGHER_BYTE: v = settle_count >> 8; break;
        case ZC_CSIPHY_DNP_PARAMS: continue;
        default: return ZC_INVALID; /* This helper is non-combo C-PHY only. */
        }
        int rc = emit(cookie, ZC_PHY, r[i].offset, v, r[i].delay_us);
        if (rc) return rc;
    }
    return ZC_OK;
}

/* cam_csiphy_core.c: reset -> common -> selected rate (active lanes) ->
 * all 3 physical trio arrays -> IRQ masks -> release_from_reset_state.
 * settle_count is already a register count, NOT nanoseconds. Android computes
 * it from its csiphy_info.settle_time / 200000000. Saved IMX766 metadata
 * reports 41; its correspondence to this register count needs qualification.
 * bits_per_trio MUST be supplied from the selected sensor's link contract.
 * Caller has established the correct PHY rails/clocks before emitting. */
static inline int
zc_cphy211_emit(zc_emit_fn emit, void *cookie, unsigned trios,
               uint16_t lane_assign, uint16_t settle_count,
               uint64_t bits_per_trio)
{
    if (!emit || trios < 1 || trios > 3 || !settle_count ||
        (lane_assign >> (trios * 4))) return ZC_INVALID;
    unsigned lanes[3] = {0}, seen = 0;
    uint32_t enable = 0;
    for (unsigned i = 0; i < trios; ++i) {
        lanes[i] = (lane_assign >> (4 * i)) & 15u;
        if (lanes[i] > 2 || (seen & (1u << lanes[i]))) return ZC_INVALID;
        seen |= 1u << lanes[i];
        enable |= 1u << (2 * lanes[i] + 1);
    }
    int row = zc_cphy211_rate_index(bits_per_trio), rc;
    if (row < 0) return row; /* Validate everything before the first write. */
    /* Reset-enter uses literal zero, not the enabled lane mask. */
    rc = zc_phy211_emit_table(emit, cookie, zc_phy211_reset_enter, 2, 0, 0);
    if (rc) return rc;
    rc = zc_phy211_emit_table(emit, cookie, zc_phy211_common, 4, settle_count, enable);
    if (rc) return rc;
    for (unsigned i = 0; i < trios; ++i) {
        rc = zc_phy211_emit_table(emit, cookie,
            zc_phy211_rates[row].lane[lanes[i]], 8, settle_count, enable);
        if (rc) return rc;
    }
    for (unsigned i = 0; i < 3; ++i) {
        rc = zc_phy211_emit_table(emit, cookie, zc_phy211_cphy[i], 37, settle_count, enable);
        if (rc) return rc;
    }
    rc = zc_phy211_emit_table(emit, cookie, zc_phy211_irq, 11, settle_count, enable);
    if (rc) return rc;
    /* Exact C-PHY reset-exit entry: 0x1000=0x0e, delay 0xbe8 us. */
    const struct zc_phy211_reg *exit = &zc_phy211_reset_exit[2];
    return emit(cookie, ZC_PHY, exit->offset, exit->value, exit->delay_us);
}

struct zc_raw10_layout {
    uint32_t width, height, stride, payload_bytes, allocation_bytes;
    uint32_t rx_cfg0, rx_cfg1, rdi_cfg0, rdi_cfg1;
    uint32_t wm_cfg, wm_size, wm_packer, frame_incr, iova;
};

/* CSI already produces MIPI-packed RAW10: decode=2, packing=1 (not old 0xf).
 * Restrict to no-padding rows for the first frame-mode bring-up; all IMX766
 * exported widths satisfy this. A padded stride is not proven in frame mode.
 * mapped_bytes means an EXCLUSIVE DMA-owned IOVA span, not a CPU buffer size.
 * A valid result is arithmetic/configuration only, NOT SMMU-map validation. */
static inline int
zc_raw10_layout_make(struct zc_raw10_layout *out, uint32_t width,
                    uint32_t height, uint64_t iova, uint64_t mapped_bytes,
                    unsigned phy, unsigned trios, uint16_t lane_assign,
                    unsigned vc)
{
    if (!out || !width || !height || width > 8192 || height > 8192 ||
        (width & 3u) || phy > 4 || !trios || trios > 3 || vc > 3 ||
        (iova & 15u) || iova < ZC_IFE_DT_IOVA_START ||
        iova >= ZC_IFE_DT_IOVA_START + ZC_IFE_DT_IOVA_LENGTH ||
        (lane_assign >> (4 * trios))) return ZC_INVALID;
    unsigned seen = 0;
    for (unsigned i = 0; i < trios; ++i) {
        unsigned lane = (lane_assign >> (i * 4)) & 15u;
        if (lane > 2 || (seen & (1u << lane))) return ZC_INVALID;
        seen |= 1u << lane;
    }
    uint64_t row = (uint64_t)width * 5 / 4;
    uint64_t bytes = row * height;
    if ((row & 15u) || bytes > UINT32_MAX || bytes > mapped_bytes ||
        bytes > ZC_IFE_DT_IOVA_START + ZC_IFE_DT_IOVA_LENGTH - iova)
        return ZC_INVALID;
    *out = (struct zc_raw10_layout){
        .width = width, .height = height, .stride = (uint32_t)row,
        .payload_bytes = (uint32_t)bytes, .allocation_bytes = (uint32_t)bytes,
        .rx_cfg0 = (trios - 1u) | ((uint32_t)lane_assign << 4) |
                   (1u << 24) | (phy << 20),
        .rx_cfg1 = 0x41u,
        .rdi_cfg0 = (1u << 31) | (1u << 30) | (vc << 22) |
                    (ZC_RAW10_DT << 16) | (2u << 12) | (1u << 2),
        .rdi_cfg1 = 2u,
        .wm_cfg = ZC_WM_FRAME_MODE_ENABLE, .wm_size = 0xffffu,
        .wm_packer = ZC_WM_PLAIN128, .frame_incr = (uint32_t)bytes,
        .iova = (uint32_t)iova
    };
    return ZC_OK;
}

struct zc_reg_value { uint32_t offset, value; };

/* Use AFTER CSID global reset; the upstream then performs another HW reset.
 * At start it writes RX cfg0/cfg1 and performs yet another HW reset.
 * Remains halted at frame boundary; caller separately resumes RDI0 (CTRL=1)
 * only when the destination and PHY are ready. No other VC/DT is combined. */
static inline int
zc_csid570_rdi0_emit(zc_emit_fn emit, void *cookie, const struct zc_raw10_layout *p)
{
    if (!emit || !p) return ZC_INVALID;
    const struct zc_reg_value v[] = {
        {ZC_CSID_RDI0_CFG0_ADDR, p->rdi_cfg0 & ~(1u << 31)},
        {ZC_CSID_RDI0_CFG1_ADDR, p->rdi_cfg1},
        {ZC_CSID_RDI0_FRM_DROP_PERIOD_ADDR, 1},
        {ZC_CSID_RDI0_FRM_DROP_PATTERN_ADDR, 0},
        {ZC_CSID_RDI0_IRQ_SUBSAMPLE_PERIOD_ADDR, 1},
        {ZC_CSID_RDI0_IRQ_SUBSAMPLE_PATTERN_ADDR, 0},
        {ZC_CSID_RDI0_PIX_DROP_PATTERN_ADDR, 0},
        {ZC_CSID_RDI0_PIX_DROP_PERIOD_ADDR, 1},
        {ZC_CSID_RDI0_LINE_DROP_PATTERN_ADDR, 0},
        {ZC_CSID_RDI0_LINE_DROP_PERIOD_ADDR, 1},
        {ZC_CSID_RDI0_ERR_RECOVERY_CFG0_ADDR, 9},
        {ZC_CSID_RDI0_CFG0_ADDR, p->rdi_cfg0},
    };
    for (size_t i = 0; i < sizeof(v)/sizeof(v[0]); ++i) {
        int rc = emit(cookie, ZC_CSID, v[i].offset, v[i].value, 0);
        if (rc) return rc;
    }
    return ZC_OK;
}

struct zc_hfr {
    uint32_t subsample_period, subsample_pattern;
    uint32_t framedrop_period, framedrop_pattern;
};

/* OFFLINE WM0 configuration only. Emits CFG=0 and leaves it disabled.
 * Caller must separately set CFG=p->wm_cfg, VFE REG_UPDATE_CMD=1, resume
 * CSID, then sensor stream-on. Sensor source only; no TPG path is provided.
 * HFR values are caller inputs, as in cam_vfe_bus_ver3_update_hfr().
 * No fixed HFR values or hardware one-shot are established by that function.
 * frame_incr is an address increment, NOT a DMA length/overflow fence. */
static inline int
zc_vfe570_wm0_emit(zc_emit_fn emit, void *cookie, const struct zc_raw10_layout *p,
                  const struct zc_hfr *hfr)
{
    if (!emit || !p || !hfr || hfr->subsample_period > 3) return ZC_INVALID;
    const struct zc_reg_value v[] = {
        {ZC_WM0_CFG, 0}, {ZC_WM0_BURST_LIMIT, ZC_WM_BURST_LIMIT},
        {ZC_WM0_IMAGE_CFG_0, p->wm_size}, {ZC_WM0_PACKER_CFG, p->wm_packer},
        {ZC_WM0_IMAGE_CFG_2, p->stride}, {ZC_WM0_IMAGE_ADDR, p->iova},
        {ZC_WM0_FRAME_INCR, p->frame_incr},
        {ZC_WM0_FRAMEDROP_PATTERN, hfr->framedrop_pattern},
        {ZC_WM0_FRAMEDROP_PERIOD, hfr->framedrop_period},
        {ZC_WM0_IRQ_SUBSAMPLE_PERIOD, hfr->subsample_period},
        {ZC_WM0_IRQ_SUBSAMPLE_PATTERN, hfr->subsample_pattern},
        {ZC_WM0_DEBUG_STATUS_CFG, 11u << 8},
    };
    for (size_t i = 0; i < sizeof(v)/sizeof(v[0]); ++i) {
        int rc = emit(cookie, ZC_VFE, v[i].offset, v[i].value, 0);
        if (rc) return rc;
    }
    return ZC_OK;
}

/* A necessary hardware completion predicate, never sufficient by itself.
 * Caller still proves: sensor source/no patterns; SOF preceded DONE; the
 * completed address belongs to this request; DMA stopped/drained; cache
 * ownership transferred; no SMMU faults. Only then publish RWFRAME1. */
static inline int
zc_raw10_completion_clean(const struct zc_raw10_layout *p,
                         uint32_t bus0, uint32_t top0, uint32_t top2,
                         uint32_t rx, uint32_t rdi, uint32_t payload_bytes)
{
    return p && (bus0 & ZC_BUS_WM0_DONE) && !(bus0 & ZC_BUS_ERROR_MASK) &&
        !(top0 & ZC_VFE_RDI0_ERROR_IRQ_MASK0) &&
        !(top2 & ZC_VFE_RDI0_ERROR_IRQ_MASK2) &&
        !(rx & (ZC_CSID_RX_FATAL_ERR_MASK | ZC_CSID_RX_PART_FATAL_ERR_MASK |
                ZC_CSID_RX_NON_FATAL_ERR_MASK | ZC_CSID_RX_DATA_ERRORS)) &&
        !(rdi & (ZC_CSID_RDI0_FATAL_ERR_MASK | ZC_CSID_RDI0_NON_FATAL_ERR_MASK)) &&
        payload_bytes == p->payload_bytes;
}
#endif
