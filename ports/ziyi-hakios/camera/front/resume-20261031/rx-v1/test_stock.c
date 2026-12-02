/* Small HOST data/serializer test. No sensor or native hardware simulation. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "front_rx_wire.h"
#include "front_rx_stock.inc"
#include "ziyi_dphy211.h"
#define N(a) (sizeof(a)/sizeof((a)[0]))
static unsigned writes,settles,phy_writes;
static uint32_t last_off,last_value;
static int emit(void *ctx,enum zc_block b,uint32_t off,uint32_t v,uint32_t delay)
{
    (void)ctx;(void)delay;assert(b==ZC_PHY && off<0x2000 && !(off&3));
    if (!phy_writes) assert(off==0x1014 && v==0);
    if (phy_writes==2) assert(off==0x1014 && v==0xd5);
    if (off<0x1000 && (off&0xff)==8) {assert(v==26);settles++;}
    last_off=off;last_value=v;phy_writes++;return 0;
}
static void table(const struct zfr_entry *e,unsigned n)
{
    for (unsigned i=0;i<n;i++) {
        uint8_t b[6]={0xa5,0,0,0,0,0x5a};unsigned count=zfr_encode(&e[i],b+1);
        assert(count==2u+e[i].data_bytes && b[0]==0xa5 && b[5]==0x5a);
        assert(((unsigned)b[1]<<8|b[2])==e[i].reg);
        assert((count==4?((unsigned)b[3]<<8|b[4]):b[3])==e[i].value);writes++;
    }
}
int main(void)
{
    table(zfr_init,N(zfr_init));table(zfr_res4,N(zfr_res4));table(zfr_tpgoff,N(zfr_tpgoff));
    table(zfr_on,N(zfr_on));table(zfr_off,N(zfr_off));assert(writes==957);
    uint8_t b[4];assert(zfr_encode(&zfr_on[1],b)==3 && !memcmp(b,"\1\0\1",3));
    assert(zfr_encode(&zfr_off[1],b)==4 && !memcmp(b,"\1\0\0\0",4));
    assert(zfr_init[4].reg==0x6010 && zfr_init[4].delay_us==30000 && zfr_off[1].delay_us==30000);
    struct zfr_entry bad={0,256,2,1,0};assert(!zfr_encode(&bad,b));bad.data_bytes=0;assert(!zfr_encode(&bad,b));
    unsigned row=1632*10/8,stride=(row+15)&~15u;
    assert(row==2040 && stride==2048 && stride*916==1875968 && stride*916<4*1024*1024);
    assert(((4u<<20)|(0x3210u<<4)|3)==0x00432103);
    assert(!zc_dphy211_emit(emit,NULL,4,0x3210,26));
    assert(settles==5 && last_off==0x1000 && last_value==2);
    printf("HOST ONLY: %u stock writes serialized; DPHY %u writes, %u settle26; RAW10 row2040 padded2048. NOT native.\n",
           writes,phy_writes,settles);
    return 0;
}
