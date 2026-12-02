/* HOST ONLY: exercise exact new table writer, not native register values. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "macro_rx_table.h"
#include "macro_rx_stock.inc"
#include "macro_request.h"
struct model {uint8_t bytes[512];unsigned attempts,nack_at,n;uint64_t time;};
static uint64_t now(void *p){return ((struct model *)p)->time;}
static int write2(void *p,const uint8_t b[2])
{
    struct model *m=p;++m->time;++m->attempts;
    if(m->attempts==m->nack_at)return ZMI_IO;
    assert(m->n+2<=sizeof(m->bytes));memcpy(m->bytes+m->n,b,2);m->n+=2;return 0;
}
static int delay(void *p,uint32_t us){((struct model *)p)->time+=us;return 0;}
int main(void)
{
    const struct zmrx_table *tables[]={&zmrx_desc_init,&zmrx_desc_res0,&zmrx_desc_tpgoff,&zmrx_desc_on,&zmrx_desc_off};
    struct model m={0};struct zmrx_table_result r;
    const struct zmrx_table_io io={&m,now,write2,delay};
    unsigned checks=0;
#define CHECK(v) do{assert(v);++checks;}while(0)
    for(unsigned t=0;t<sizeof(tables)/sizeof(tables[0]);++t) {
        m=(struct model){.time=1000};
        CHECK(!zmrx_write_table(&io,tables[t],100000,&r));CHECK(r.acked==tables[t]->count);
        CHECK(m.n==2*tables[t]->count);
        uint32_t fnv=2166136261u;
        for(unsigned i=0;i<m.n;++i)fnv=(fnv^m.bytes[i])*16777619u;
        for(unsigned i=0;i<tables[t]->count;++i)
            CHECK(m.bytes[2*i]==tables[t]->entries[i].reg&&m.bytes[2*i+1]==tables[t]->entries[i].value);
        printf("HOST_WIRE %s count=%u fnv32=%08x\n",tables[t]->name,r.acked,fnv);
    }
    /* FE10, FE00 repetition and bank changes must not collapse. */
    CHECK(zmrx_init[64].reg==0xfe&&zmrx_init[64].value==0x10);
    CHECK(zmrx_init[67].reg==0xfe&&zmrx_init[68].reg==0xfe&&zmrx_init[69].reg==0xfe&&zmrx_init[70].reg==0xfe);
    m=(struct model){.nack_at=3};CHECK(zmrx_write_table(&io,&zmrx_desc_init,100000,&r)==ZMI_IO);
    CHECK(r.acked==2&&m.attempts==3); /* no hidden retry or later table write */
    struct zmrx_entry bad[2]={{0xfe,0,1,1,0},{0x100,1,1,1,0}};
    struct zmrx_table invalid={"invalid",bad,2};m=(struct model){0};
    CHECK(zmrx_write_table(&io,&invalid,1000,&r)==ZMI_ARGUMENT&&m.attempts==0);
    bad[1]=(struct zmrx_entry){0x3e,0x190,1,1,0};
    CHECK(zmrx_write_table(&io,&invalid,1000,&r)==ZMI_ARGUMENT&&m.attempts==0);
    bad[1]=(struct zmrx_entry){0x3e,0x90,2,1,0};
    CHECK(zmrx_write_table(&io,&invalid,1000,&r)==ZMI_ARGUMENT&&m.attempts==0);
    bad[1]=(struct zmrx_entry){0x3e,0x90,1,2,0};
    CHECK(zmrx_write_table(&io,&invalid,1000,&r)==ZMI_ARGUMENT&&m.attempts==0);
    m=(struct model){.time=1000};CHECK(zmrx_write_table(&io,&zmrx_desc_init,1000,&r)==ZMI_TIMEOUT&&m.attempts==0);
    const struct zmrx_entry waits[]={{0xfe,0,1,1,100},{0xfe,0,1,1,200}};
    const struct zmrx_table delaytest={"delay",waits,2};m=(struct model){0};
    CHECK(!zmrx_write_table(&io,&delaytest,500,&r)&&m.time==302&&m.attempts==2);
    m=(struct model){0};CHECK(zmrx_write_table(&io,&delaytest,250,&r)==ZMI_TIMEOUT&&m.time==102);
    struct zmrx_stats a={0},b={.packets=100,.irq=0x4001ff,.header=0x2b07d0},c=b;
    c.packets=300;CHECK(zmrx_packets_valid(a,b,c));
    struct zmrx_stats d=c;d.ecc=1;CHECK(!zmrx_packets_valid(a,b,d));
    d=c;d.crc=1;CHECK(!zmrx_packets_valid(a,b,d));
    d=c;d.header=0x2b07f8;CHECK(!zmrx_packets_valid(a,b,d));
    d=c;d.header=0x6b07d0;CHECK(!zmrx_packets_valid(a,b,d));
    d=c;d.irq|=1u<<13;CHECK(!zmrx_packets_valid(a,b,d));
    d=c;d.packets=b.packets;CHECK(!zmrx_packets_valid(a,b,d));
    d=c;d.packets=UINT32_MAX;CHECK(!zmrx_packets_valid(a,b,d));
    struct zmb_request q={.stage=2,.ziyi=1,.hello=1,.ram_root=true,.seconds=30,.pin_trial=7475,.keep_votes=1};
    CHECK(zmb_request_allowed(&q));q.stage=1;CHECK(!zmb_request_allowed(&q));
    q.stage=2;q.pin_trial=7574;CHECK(!zmb_request_allowed(&q));
    CHECK(sizeof(zmb_conflicts)/sizeof(zmb_conflicts[0])>=20);
    printf("PASS HOST stock8/order/width/deadline/RX predicates: %u checks; values are synthetic, NOT native RX\n",checks);
    return 0;
}
