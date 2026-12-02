/* HOST synthetic memory only, not native sensor/DMA evidence. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "macro_dma_layout.h"
static unsigned addresses;static uint32_t cfg,size,stride,incr;
static int emit(void *p,enum zc_block b,uint32_t o,uint32_t v,uint32_t wait)
{
    (void)p;assert(b==ZC_VFE&&!wait);
    if(o==ZC_WM0_IMAGE_ADDR)++addresses;
    if(o==ZC_WM0_CFG)cfg=v;if(o==ZC_WM0_IMAGE_CFG_0)size=v;
    if(o==ZC_WM0_IMAGE_CFG_2)stride=v;if(o==ZC_WM0_FRAME_INCR)incr=v;
    return 0;
}
static unsigned pixel(unsigned x,unsigned y){return (x+7*y)&1023;}
int main(void)
{
    const unsigned capacity=4u<<20;struct zc_raw10_layout L;unsigned checks=0;
#define CHECK(x) do{assert(x);++checks;}while(0)
    CHECK(!zmd_layout_make(&L,0x10000000,capacity));
    CHECK(L.width==1600&&L.height==1200&&L.stride==2000&&L.payload_bytes==2400000);
    CHECK(L.rx_cfg0==0&&L.rdi_cfg0==0xc02b2004&&L.wm_cfg==0x10001&&L.wm_size==0xffff);
    CHECK(zmd_layout_make(&L,0x10000001,capacity)==ZC_INVALID);
    CHECK(zmd_layout_make(&L,0x10000000,2399999)==ZC_INVALID);
    CHECK(!zmd_layout_make(&L,0x10000000,capacity));
    struct zc_hfr hfr={0,1,0,1};CHECK(!zc_vfe570_wm0_emit(emit,NULL,&L,&hfr));
    CHECK(addresses==1&&cfg==0&&size==0xffff&&stride==2000&&incr==2400000);
    uint8_t *allocation=malloc(capacity+32);assert(allocation);memset(allocation,0xa5,capacity+32);
    uint8_t *b=allocation+16;struct zmd_audit a;
    CHECK(!zmd_audit_raw10(b,capacity,&a)&&a.guard&&a.untouched_rows==1200);
    uint64_t total=0,halves[2]={0};
    for(unsigned y=0;y<1200;++y)for(unsigned x=0;x<1600;x+=4) {
        uint8_t *p=b+(size_t)y*2000+x/4*5;p[4]=0;
        for(unsigned k=0;k<4;++k) {
            unsigned v=pixel(x+k,y);p[k]=(uint8_t)(v>>2);p[4]|=(uint8_t)((v&3)<<(2*k));
            total+=v;halves[y>=600]+=v;
        }
    }
    CHECK(!zmd_audit_raw10(b,capacity,&a));
    CHECK(a.pixels==1920000&&a.sum==total&&a.min==0&&a.max==1023&&!a.untouched_rows&&a.guard);
    CHECK(a.half_pixels[0]==960000&&a.half_pixels[1]==960000&&a.half_sum[0]==halves[0]&&a.half_sum[1]==halves[1]);
    CHECK(!a.half_untouched_rows[0]&&!a.half_untouched_rows[1]);
    for(unsigned y=0;y<1200;++y) {
        const uint8_t *p=b+(size_t)y*2000+1995;
        for(unsigned k=0;k<4;++k)assert((((unsigned)p[k]<<2)|((p[4]>>(2*k))&3))==pixel(1596+k,y));
    }
    checks++;
    uint32_t hash=a.hash;b[ZMD_BYTES]=0;
    CHECK(!zmd_audit_raw10(b,capacity,&a)&&!a.guard&&a.hash==hash);
    b[ZMD_BYTES]=0xa5;memset(b+600*2000,0xa5,600*2000);
    CHECK(!zmd_audit_raw10(b,capacity,&a)&&a.guard&&a.half_untouched_rows[1]==600&&!a.half_untouched_rows[0]);
    CHECK(zmd_audit_raw10(b,ZMD_BYTES,&a)==ZC_INVALID);
    for(unsigned i=0;i<16;++i)assert(allocation[i]==0xa5&&allocation[capacity+16+i]==0xa5);
    CHECK((ZMD_FSR_FAULTS&0x400)==0&&(ZMD_FSR_FAULTS&(1u<<30))!=0);
    CHECK(zmd_gate_restored(0x80000000,0)&&!zmd_gate_restored(1,0)&&!zmd_gate_restored(UINT32_MAX,1));
    free(allocation);
    printf("PASS HOST %u layout/audit checks: frame mode, no padding;1920000pixels/2400000bytes/top-bottom/tail/SS mask.\n",checks);
    return 0;
}
