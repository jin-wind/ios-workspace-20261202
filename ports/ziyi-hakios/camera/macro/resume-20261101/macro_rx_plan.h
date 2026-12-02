/* SPDX-License-Identifier: GPL-2.0-only
 * INERT next-stage plan. NOT included by macro_probe.inc. Reuse dphy211;
 * no power/clock/MMIO/sensor/CSI/SMMU/DMA execution here. MAIN must first
 * qualify the native macro ID, fixed wire order, journal and clean return.
 */
#ifndef ZIYI_MACRO_RX_PLAN_H
#define ZIYI_MACRO_RX_PLAN_H
#include "ziyi_dphy211.h"
static inline int zmb_rx_plan(zc_emit_fn emit,void *cookie)
{return zc_dphy211_emit(emit,cookie,1,0,28);}
static inline int zmb_macro_raw10_layout(struct zc_raw10_layout *out,
                                       uint64_t exclusive_iova,uint64_t mapped_bytes)
{
    int rc=zc_raw10_layout_make(out,1600,1200,exclusive_iova,mapped_bytes,0,1,0,0);
    if(rc)return rc;
    /* Existing layout helper is C-PHY-first. Do NOT forward its bit24 for
     * macro D-PHY: lane_count_minus_one=0, assignment=0, PHY selector=0. */
    out->rx_cfg0=0;
    return ZC_OK;
}
#endif
