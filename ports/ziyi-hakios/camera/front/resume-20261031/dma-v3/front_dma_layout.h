/* Front-only stock res4 layout; does not change the rear frame-mode helper.
 * MiCode 24856283 cam_vfe_bus_ver3.c:854..877,1414..1418,3531..3602:
 * MIPI RAW10 + default_line_based + already packed by CSID => PLAIN128,
 * CFG=1, width=ALIGNUP(pixel_width*5/4,16)/16, IMAGE_CFG0=height<<16|width,
 * IMAGE_CFG2=stride, IMAGE_CFG1=h_init=0, frame_incr=stride*slice_height.
 * This is a source-derived front candidate, NOT native padding qualification.
 */
#ifndef ZIYI_FRONT_DMA_LAYOUT_H
#define ZIYI_FRONT_DMA_LAYOUT_H
#include <stdbool.h>
#ifdef KERNEL
#include "../ziyi_capture_helpers.h"
#else
#include "ziyi_capture_helpers.h"
#endif

#define ZFD_WIDTH 1632u
#define ZFD_HEIGHT 916u
#define ZFD_ROW_BYTES 2040u
#define ZFD_STRIDE 2048u
#define ZFD_ACTIVE_BYTES (ZFD_ROW_BYTES * ZFD_HEIGHT)
#define ZFD_SPAN_BYTES (ZFD_STRIDE * ZFD_HEIGHT)
#define ZFD_PAD_BYTES ((ZFD_STRIDE - ZFD_ROW_BYTES) * ZFD_HEIGHT)
#define ZFD_FILL_BYTE 0xa5u

struct zfd_layout {
    struct zc_raw10_layout hw;
    uint32_t row_bytes, active_bytes, span_bytes, padding_bytes;
};
static inline int zfd_layout_make(struct zfd_layout *out,uint64_t iova,uint64_t mapped_bytes)
{
    if (!out || (iova&15) || iova<ZC_IFE_DT_IOVA_START ||
        iova>=ZC_IFE_DT_IOVA_START+ZC_IFE_DT_IOVA_LENGTH ||
        ZFD_SPAN_BYTES>mapped_bytes || ZFD_SPAN_BYTES>ZC_IFE_DT_IOVA_START+ZC_IFE_DT_IOVA_LENGTH-iova)
        return ZC_INVALID;
    *out=(struct zfd_layout){
        .hw={.width=ZFD_WIDTH,.height=ZFD_HEIGHT,.stride=ZFD_STRIDE,
            /* Shared rear helper's legacy name: here payload_bytes is the DMA/
             * RWFRAME1 storage span INCLUDING padding, not valid pixel bytes. */
            .payload_bytes=ZFD_SPAN_BYTES,.allocation_bytes=ZFD_SPAN_BYTES,
            .rx_cfg0=0x00432103u,.rx_cfg1=0x41u,
            .rdi_cfg0=0xc02b2004u,.rdi_cfg1=2u,
            .wm_cfg=1u,.wm_size=(ZFD_HEIGHT<<16)|(ZFD_STRIDE/16),
            .wm_packer=ZC_WM_PLAIN128,.frame_incr=ZFD_SPAN_BYTES,.iova=(uint32_t)iova},
        .row_bytes=ZFD_ROW_BYTES,.active_bytes=ZFD_ACTIVE_BYTES,.span_bytes=ZFD_SPAN_BYTES,.padding_bytes=ZFD_PAD_BYTES
    };
    return ZC_OK;
}
static inline bool zfd_span_ok(const struct zfd_layout *p,size_t bytes)
{
    return p && p->hw.width==ZFD_WIDTH && p->hw.height==ZFD_HEIGHT && p->hw.stride==ZFD_STRIDE &&
        p->row_bytes==ZFD_ROW_BYTES && p->active_bytes==ZFD_ACTIVE_BYTES &&
        p->span_bytes==ZFD_SPAN_BYTES && p->padding_bytes==ZFD_PAD_BYTES && bytes>=ZFD_SPAN_BYTES;
}
struct zfd_audit {
    uint64_t pixels,sum;
    uint32_t min,max,hash,top_hash,bottom_hash;
    uint64_t half_pixels[2],half_sum[2];
    uint32_t half_min[2],half_max[2],half_untouched_rows[2],padding_hash;
    uint32_t unchanged_active_bytes,untouched_rows,padding_changed;
    bool tail_guard;
};
/* Diagnostic only. Padding can contain ANY byte. Never decode/hash it as pixels;
 * an unchanged sentinel is reported, not used as a made-up optical threshold. */
static inline int zfd_audit_raw10(const struct zfd_layout *p,const uint8_t *data,size_t bytes,struct zfd_audit *a)
{
    if (!data || !a || !zfd_span_ok(p,bytes)) return ZC_INVALID;
    *a=(struct zfd_audit){.min=1023,.hash=0x811c9dc5u,.top_hash=0x811c9dc5u,.bottom_hash=0x811c9dc5u,
        .half_min={1023,1023},.padding_hash=0x811c9dc5u,.tail_guard=true};
    for (unsigned y=0;y<ZFD_HEIGHT;y++) {
        const uint8_t *row=data+(size_t)y*ZFD_STRIDE; unsigned unchanged=0,half=y>=ZFD_HEIGHT/2;
        for (unsigned j=0;j<ZFD_ROW_BYTES;j++) {
            a->hash=(a->hash^row[j])*16777619u;
            if (y<ZFD_HEIGHT/2) a->top_hash=(a->top_hash^row[j])*16777619u;
            else a->bottom_hash=(a->bottom_hash^row[j])*16777619u;
            unchanged+=row[j]==ZFD_FILL_BYTE;
        }
        a->unchanged_active_bytes+=unchanged;
        a->untouched_rows+=unchanged==ZFD_ROW_BYTES;
        a->half_untouched_rows[half]+=unchanged==ZFD_ROW_BYTES;
        for (unsigned x=0;x<ZFD_WIDTH;x+=4) {
            unsigned j=x/4*5;
            for (unsigned k=0;k<4;k++) {
                unsigned v=((unsigned)row[j+k]<<2)|((row[j+4]>>(2*k))&3u);
                a->pixels++;a->sum+=v;
                a->half_pixels[half]++;a->half_sum[half]+=v;
                if (v<a->half_min[half]) a->half_min[half]=v;
                if (v>a->half_max[half]) a->half_max[half]=v;
                if (v<a->min) a->min=v;
                if (v>a->max) a->max=v;
            }
        }
        for (unsigned j=ZFD_ROW_BYTES;j<ZFD_STRIDE;j++) {
            a->padding_changed+=row[j]!=ZFD_FILL_BYTE;
            a->padding_hash=(a->padding_hash^row[j])*16777619u;
        }
    }
    for (size_t i=ZFD_SPAN_BYTES;i<bytes;i++) if (data[i]!=ZFD_FILL_BYTE) a->tail_guard=false;
    return ZC_OK;
}
/* Only AFTER hardware quiescence and cache handoff. Padding is not image data;
 * zero it before retaining/copying the stride*height span (no stale byte export). */
static inline int zfd_zero_padding(const struct zfd_layout *p,uint8_t *data,size_t bytes)
{
    if (!data || !zfd_span_ok(p,bytes)) return ZC_INVALID;
    for (unsigned y=0;y<ZFD_HEIGHT;y++)
        for (unsigned j=ZFD_ROW_BYTES;j<ZFD_STRIDE;j++) data[(size_t)y*ZFD_STRIDE+j]=0;
    return ZC_OK;
}
#endif
