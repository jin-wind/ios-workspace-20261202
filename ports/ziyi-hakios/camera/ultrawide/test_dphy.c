/* Host test: ziyi_dphy211.h plan for IMX355 (4 lanes 0x3210, settle 28) and refusals. */
#include <stdio.h>
#include <assert.h>
#include "ziyi_dphy211.h"
static unsigned n; static uint32_t off[256], val[256], dly[256];
static int rec(void *c, enum zc_block b, uint32_t o, uint32_t v, uint32_t w)
{ (void)c; assert(b==ZC_PHY && o<0x2000 && !(o&3)); off[n]=o; val[n]=v; dly[n]=w; n++; return 0; }
int main(void)
{
    uint32_t e;
    assert(!zc_dphy211_lane_enable(4,0x3210,&e) && e==0xd5);
    assert(!zc_dphy211_lane_enable(1,0x0,&e) && e==0x81);       /* GC02M1: 1 lane, lane 0 */
    assert(zc_dphy211_lane_enable(4,0x3310,&e)==ZC_INVALID);
    assert(zc_dphy211_lane_enable(5,0x3210,&e)==ZC_INVALID);
    assert(zc_dphy211_emit(rec,NULL,4,0x3210,0)==ZC_INVALID && n==0);
    assert(!zc_dphy211_emit(rec,NULL,4,0x3210,28));
    /* reset enter 2 + common 4 + 5 lanes x (23 - DNP - SKEW) + irq 11 + reset exit 1 */
    unsigned per=0; for(unsigned p=0;p<5;p++) for(unsigned i=0;i<23;i++)
        if(zc_phy211_dphy[p][i].kind!=ZC_CSIPHY_DNP_PARAMS && zc_phy211_dphy[p][i].kind!=ZC_CSIPHY_SKEW_CAL) per++;
    assert(n==2+4+per+11+1);
    assert(off[0]==0x1014 && val[0]==0 && off[1]==0x1000 && val[1]==1 && dly[1]==1);
    assert(off[2]==0x1014 && val[2]==0xd5);
    unsigned settle=0; for(unsigned i=0;i<n;i++) if((off[i]&0xff)==0x08 && off[i]<0x1000) { assert(val[i]==28); settle++; }
    assert(settle==5);
    assert(off[n-1]==0x1000 && val[n-1]==0x02);
    printf("dphy plan ok: %u writes, lane_enable 0xd5, settle 28 on 5 lane positions, exit 0x1000=0x02\n",n);
    return 0;
}
