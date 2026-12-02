/* HOST synthetic buffers only; neither this test nor its output is native data. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "front_dma_layout.h"
#include "sys/hakios.camera.h"
#include "ziyi_camdev.h"

_Static_assert(sizeof(struct hakios_camera_frame)==120,"existing RWFRAME1 ABI");
static unsigned cases,addresses,emits;static bool skip_addr;
static uint32_t emitted_stride,emitted_size,emitted_incr,emitted_packer;
static int emit(void *ctx,enum zc_block b,uint32_t off,uint32_t v,uint32_t delay)
{
    (void)ctx;assert(b==ZC_VFE && !delay);emits++;
    if (off==ZC_WM0_IMAGE_ADDR && !skip_addr) {assert(v==0x10000000);addresses++;}
    if (off==ZC_WM0_CFG) assert(v==0); /* emitter alone never starts DMA */
    if (off==ZC_WM0_IMAGE_CFG_0) emitted_size=v;
    if (off==ZC_WM0_IMAGE_CFG_2) emitted_stride=v;
    if (off==ZC_WM0_FRAME_INCR) emitted_incr=v;
    if (off==ZC_WM0_PACKER_CFG) emitted_packer=v;
    return 0;
}
static unsigned pixel(unsigned x,unsigned y) {return (x+7*y)&1023;}
static void fill_pixels(uint8_t *data)
{
    for (unsigned y=0;y<ZFD_HEIGHT;y++) for (unsigned x=0;x<ZFD_WIDTH;x+=4) {
        uint8_t *p=data+(size_t)y*ZFD_STRIDE+x/4*5;p[4]=0;
        for (unsigned k=0;k<4;k++) {unsigned v=pixel(x+k,y);p[k]=(uint8_t)(v>>2);p[4]|=(uint8_t)((v&3)<<(2*k));}
    }
}
static void same_pixels(const struct zfd_audit *a,const struct zfd_audit *b)
{
    assert(a->pixels==b->pixels && a->sum==b->sum && a->min==b->min && a->max==b->max);
    assert(a->hash==b->hash && a->top_hash==b->top_hash && a->bottom_hash==b->bottom_hash);
    assert(a->unchanged_active_bytes==b->unchanged_active_bytes && a->untouched_rows==b->untouched_rows);
    for (unsigned h=0;h<2;h++) {
        assert(a->half_pixels[h]==b->half_pixels[h] && a->half_sum[h]==b->half_sum[h]);
        assert(a->half_min[h]==b->half_min[h] && a->half_max[h]==b->half_max[h]);
        assert(a->half_untouched_rows[h]==b->half_untouched_rows[h]);
    }
}
int main(void)
{
    const unsigned capacity=4u<<20;struct zfd_layout L;
    assert(!zfd_layout_make(&L,0x10000000,capacity));
    assert(L.active_bytes==1868640 && L.span_bytes==1875968 && L.padding_bytes==7328 && L.row_bytes==2040);
    assert(L.hw.width==1632 && L.hw.height==916 && L.hw.stride==2048 && L.hw.payload_bytes==L.span_bytes);
    assert(L.hw.rx_cfg0==0x00432103 && L.hw.rdi_cfg0==0xc02b2004);
    assert(L.hw.wm_cfg==1 && L.hw.wm_size==0x03940080 && L.hw.wm_packer==0 && L.hw.frame_incr==L.span_bytes);cases++;
    assert(zfd_layout_make(NULL,0x10000000,capacity));
    assert(zfd_layout_make(&L,0x10000001,capacity));
    assert(zfd_layout_make(&L,0,capacity));
    assert(zfd_layout_make(&L,UINT64_MAX,capacity));
    assert(zfd_layout_make(&L,0x10000000,ZFD_SPAN_BYTES-1));
    assert(zfd_layout_make(&L,ZC_IFE_DT_IOVA_START+ZC_IFE_DT_IOVA_LENGTH-16,capacity));cases+=6;
    assert(!zfd_layout_make(&L,0x10000000,capacity));
    struct zc_hfr hfr={0,1,0,1};
    skip_addr=true;assert(!zc_vfe570_wm0_emit(emit,NULL,&L.hw,&hfr));
    skip_addr=false;assert(!zc_vfe570_wm0_emit(emit,NULL,&L.hw,&hfr));
    assert(addresses==1 && emitted_size==0x03940080 && emitted_stride==2048 && emitted_incr==1875968 && emitted_packer==0);cases++;
    /* Previous main/UW layout API still refuses padded widths and remains frame-based. */
    struct zc_raw10_layout rear,uw;
    assert(!zc_raw10_layout_make(&rear,2048,1536,0x10000000,capacity,1,3,0x210,0));
    assert(rear.wm_cfg==0x10001 && rear.wm_size==0xffff && rear.stride==2560 && rear.payload_bytes==3932160);
    assert(!zc_raw10_layout_make(&uw,1600,928,0x10000000,capacity,2,1,0,0));uw.rx_cfg0=0x00232103;
    assert(uw.wm_cfg==0x10001 && uw.wm_size==0xffff && uw.stride==2000 && uw.payload_bytes==1856000);
    assert(zc_raw10_layout_make(&rear,1632,916,0x10000000,capacity,4,1,0,0));cases++;

    uint8_t *alloc=malloc(capacity+32);assert(alloc);memset(alloc,0xa5,capacity+32);uint8_t *data=alloc+16;
    struct zfd_audit empty,a,b;
    assert(!zfd_audit_raw10(&L,data,capacity,&empty));
    assert(empty.untouched_rows==916 && empty.unchanged_active_bytes==1868640 && empty.pixels==1494912);
    assert(empty.padding_changed==0 && empty.tail_guard);cases++;
    fill_pixels(data);
    assert(!zfd_audit_raw10(&L,data,capacity,&a));
    uint64_t sum=0;for (unsigned y=0;y<916;y++) for (unsigned x=0;x<1632;x++) sum+=pixel(x,y);
    assert(a.pixels==1494912 && a.sum==sum && a.min==0 && a.max==1023 && a.untouched_rows==0);
    assert(a.half_pixels[0]==747456 && a.half_pixels[1]==747456 && a.half_sum[0]+a.half_sum[1]==sum);
    assert(!a.half_untouched_rows[0] && !a.half_untouched_rows[1]);
    assert(a.tail_guard && a.padding_changed==0);cases++;
    for (unsigned y=0;y<916;y++) memset(data+(size_t)y*2048+2040,0xff,8);
    assert(!zfd_audit_raw10(&L,data,capacity,&b));same_pixels(&a,&b);
    assert(b.padding_changed==7328 && b.tail_guard);cases++;
    assert(b.padding_hash!=a.padding_hash);
    /* Last pixels / both halves: distinguish row stride from active row length. */
    for (unsigned y=0;y<916;y++) {
        const uint8_t *p=data+(size_t)y*2048+2035;
        for (unsigned k=0;k<4;k++) assert((((unsigned)p[k]<<2)|((p[4]>>(2*k))&3))==pixel(1628+k,y));
    }cases++;
    assert(!zfd_zero_padding(&L,data,capacity));
    assert(!zfd_audit_raw10(&L,data,capacity,&b));same_pixels(&a,&b);
    for (unsigned y=0;y<916;y++) for (unsigned j=2040;j<2048;j++) assert(data[(size_t)y*2048+j]==0);
    for (unsigned i=0;i<16;i++) assert(alloc[i]==0xa5 && alloc[16+capacity+i]==0xa5);
    assert(b.tail_guard);cases++;
    data[L.span_bytes]=0;
    assert(!zfd_audit_raw10(&L,data,capacity,&b));same_pixels(&a,&b);assert(!b.tail_guard);cases++;
    data[L.span_bytes]=0xa5;
    assert(zfd_audit_raw10(&L,data,L.span_bytes-1,&b));
    assert(zfd_zero_padding(&L,data,L.span_bytes-1));
    struct zfd_layout bad=L;bad.row_bytes=2048;assert(zfd_audit_raw10(&bad,data,capacity,&b));cases+=3;
    /* Host-only ABI fixture: payload length is stride*height, not active_bytes.
     * Do not fabricate a live cdev mode's line_ns/exposure/gain/black metadata. */
    struct hakios_camera_frame header={0};memcpy(header.magic,HAKIOS_CAMERA_MAGIC,8);
    header.header_bytes=sizeof(header);header.width=1632;header.height=916;header.stride=2048;header.format=1;
    assert(header.header_bytes+(uint64_t)header.stride*header.height==1876088);
    assert(header.width/4*5==2040 && header.line_ns==0);cases++;
    free(alloc);
    printf("HOST SYNTHETIC ONLY: %u cases; pixels1494912 active1868640 span1875968 padding7328; padding ignored/zeroed, last pixels/tail guards checked; no fps/native claim.\n",cases);
    return 0;
}
