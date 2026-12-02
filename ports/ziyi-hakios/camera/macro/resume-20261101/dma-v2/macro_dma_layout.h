/* SPDX-License-Identifier: GPL-2.0-only
 * GC02M1 native RX mode: RAW10 1600x1200, row=stride2000, no padding change.
 * Use the existing frame-mode helper, only clear its C-PHY bit for PHY0 D-PHY.
 */
#ifndef ZIYI_MACRO_DMA_LAYOUT_H
#define ZIYI_MACRO_DMA_LAYOUT_H
#include <stdbool.h>
#ifdef KERNEL
#include "../ziyi_capture_helpers.h"
#else
#include "ziyi_capture_helpers.h"
#endif
#define ZMD_WIDTH 1600u
#define ZMD_HEIGHT 1200u
#define ZMD_STRIDE 2000u
#define ZMD_BYTES (ZMD_STRIDE*ZMD_HEIGHT)
#define ZMD_PIXELS (ZMD_WIDTH*ZMD_HEIGHT)
#define ZMD_FILL_BYTE 0xa5u
/* Pinned MiCode24856283 arm-smmu.h:215..238 + arm-smmu.c context_fault():
 * MULTI31 | SS30 | UUT8 | ASF7 | TLBLKF6 | TLBMCF5 | EF4 | PF3 | AFF2 | TF1.
 * Do not inherit the old stream mask's missing SS bit or its unproved FORMAT
 * label. Raw0x400 is printed as a residual outside this PRIMARY fault mask. */
#define ZMD_FSR_FAULTS 0xc00001feu
static inline bool zmd_gate_restored(uint32_t value,uint32_t before)
{return value!=UINT32_MAX&&((value^before)&1u)==0;} /* control bit only, not live halt/status */

static inline int zmd_layout_make(struct zc_raw10_layout *out,uint64_t iova,uint64_t bytes)
{
    int rc=zc_raw10_layout_make(out,ZMD_WIDTH,ZMD_HEIGHT,iova,bytes,0,1,0,0);
    if(rc)return rc;
    out->rx_cfg0=0; /* PHY0, D-PHY, one lane, assignment0 */
    return ZC_OK;
}
struct zmd_audit {
    uint64_t pixels,sum,half_pixels[2],half_sum[2];
    uint32_t min,max,hash,half_hash[2],half_min[2],half_max[2];
    uint32_t unchanged_bytes,untouched_rows,half_untouched_rows[2];
    bool guard;
};
static inline int zmd_audit_raw10(const uint8_t *data,size_t bytes,struct zmd_audit *a)
{
    if(!data||!a||bytes<ZMD_BYTES+16u)return ZC_INVALID; /* require a real guard span */
    *a=(struct zmd_audit){.min=1023,.hash=0x811c9dc5u,.half_hash={0x811c9dc5u,0x811c9dc5u},
        .half_min={1023,1023},.guard=true};
    for(unsigned y=0;y<ZMD_HEIGHT;++y) {
        const uint8_t *row=data+(size_t)y*ZMD_STRIDE;unsigned h=y>=ZMD_HEIGHT/2,unchanged=0;
        for(unsigned j=0;j<ZMD_STRIDE;++j) {
            a->hash=(a->hash^row[j])*16777619u;a->half_hash[h]=(a->half_hash[h]^row[j])*16777619u;
            unchanged+=row[j]==ZMD_FILL_BYTE;
        }
        a->unchanged_bytes+=unchanged;a->untouched_rows+=unchanged==ZMD_STRIDE;
        a->half_untouched_rows[h]+=unchanged==ZMD_STRIDE;
        for(unsigned x=0;x<ZMD_WIDTH;x+=4) {
            unsigned j=x/4*5;
            for(unsigned k=0;k<4;++k) {
                unsigned v=((unsigned)row[j+k]<<2)|((row[j+4]>>(2*k))&3u);
                ++a->pixels;a->sum+=v;++a->half_pixels[h];a->half_sum[h]+=v;
                if(v<a->min)a->min=v;if(v>a->max)a->max=v;
                if(v<a->half_min[h])a->half_min[h]=v;if(v>a->half_max[h])a->half_max[h]=v;
            }
        }
    }
    for(size_t i=ZMD_BYTES;i<bytes;++i)if(data[i]!=ZMD_FILL_BYTE)a->guard=false;
    return ZC_OK;
}
#endif
