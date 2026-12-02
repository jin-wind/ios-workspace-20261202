/* HOST INERT PLAN ONLY: not an RX or DMA result. */
#include <assert.h>
#include <stdio.h>
#include "macro_rx_plan.h"
static unsigned n,fail_at;static uint32_t off[256],val[256];
static int rec(void *cookie,enum zc_block b,uint32_t o,uint32_t v,uint32_t delay)
{
    (void)cookie;(void)delay;assert(b==ZC_PHY&&o<0x2000&&!(o&3)&&n<256);
    off[n]=o;val[n]=v;++n;return n==fail_at?-77:0;
}
int main(void)
{
    uint32_t enable;struct zc_raw10_layout p;
    assert(!zc_dphy211_lane_enable(1,0,&enable)&&enable==0x81);
    assert(!zmb_rx_plan(rec,NULL));unsigned total=n;
    assert(off[0]==0x1014&&val[0]==0&&off[1]==0x1000&&val[1]==1);
    assert(off[2]==0x1014&&val[2]==0x81);
    assert(off[n-1]==0x1000&&val[n-1]==2);
    unsigned settles=0;
    for(unsigned i=0;i<n;++i)if(off[i]<0x1000&&(off[i]&255)==8){assert(val[i]==28);++settles;}
    assert(settles==5);
    for(unsigned i=1;i<=total;++i){n=0;fail_at=i;assert(zmb_rx_plan(rec,NULL)==-77&&n==i);}
    n=0;fail_at=0;
    assert(zc_dphy211_emit(rec,NULL,1,0,0)==ZC_INVALID&&n==0);
    assert(zc_dphy211_emit(rec,NULL,1,0x10,28)==ZC_INVALID&&n==0);
    assert(zc_dphy211_emit(rec,NULL,0,0,28)==ZC_INVALID&&n==0);
    assert(!zmb_macro_raw10_layout(&p,0x10000000,2400000));
    assert(p.width==1600&&p.height==1200&&p.stride==2000&&p.payload_bytes==2400000);
    assert(p.rx_cfg0==0&&p.rdi_cfg0==0xc02b2004);
    assert(zmb_macro_raw10_layout(&p,0x10000000,2399999)==ZC_INVALID);
    assert(zmb_macro_raw10_layout(&p,0x10000001,2400000)==ZC_INVALID);
    printf("PASS HOST INERT RX PLAN: %u emissions/failure stops; DPHY0/1lane/0x81; RAW10 1600x1200 stride2000 bytes2400000; NO hardware\n",total);
    return 0;
}
