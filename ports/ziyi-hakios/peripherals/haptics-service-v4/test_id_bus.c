/* Host-only phase-aware electrical/transaction model for the actual v2 header.
 * This is not proof of the phone's pad voltages, slave or wiring. */
#include "ziyi_haptic_id_bus.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

struct mock {
    struct zhd_bus *bus;
    uint32_t cfg[2],latch[2],initial[2];
    unsigned writes,reads,active_high_writes,max_delay;
    uint64_t elapsed;
    uint8_t reply;
    enum zhd_phase nack;
    bool stuck_clock,stuck_sda_low,stuck_sda_high,cfg_fault,tx_fault,restore_fault,cancel,writing;
};
static unsigned checks;
#define CHECK(x) do { checks++; assert(x); } while(0)
static uint32_t read_pin(void *p,unsigned pin,unsigned off)
{
    struct mock *m=p; struct zhd_bus *b=m->bus; assert(pin<2 && (off==0 || off==4)); m->reads++;
    if(off==0) return m->cfg[pin]^((m->restore_fault && b->phase==ZHD_RESTORE)?4u:0u);
    bool pad=true;
    /* EGPIO_PRESENT + !APPS: GPIO output has no authority over the wire. */
    bool owns=!(m->cfg[pin]&ZHD_PRESENT) || (m->cfg[pin]&ZHD_APPS);
    if(owns && (m->cfg[pin]&ZHD_OE)) pad=(m->latch[pin]&2)!=0;
    else if(pin==ZHD_SDA) {
        if(b->phase==ZHD_ADDR_W || b->phase==ZHD_REG || b->phase==ZHD_ADDR_R) {
            if(b->slot==8) pad=b->phase==m->nack;
            if(m->tx_fault && b->phase==ZHD_ADDR_W && b->slot==0) pad=false;
        }
        if(b->phase==ZHD_DATA && b->slot<8 && !m->writing) pad=((m->reply>>(7-b->slot))&1)!=0;
        if(b->phase==ZHD_DATA && b->slot==8 && m->writing) pad=m->nack==ZHD_DATA;
    }
    if(pin==ZHD_SCL && m->stuck_clock) pad=false;
    if(pin==ZHD_SDA && m->stuck_sda_low) pad=false;
    if(pin==ZHD_SDA && m->stuck_sda_high) pad=true;
    return m->latch[pin]|(pad?1u:0u);
}
static void write_pin(void *p,unsigned pin,unsigned off,uint32_t value)
{
    struct mock *m=p; assert(pin<2 && (off==0 || off==4)); m->writes++;
    if(off==4) {
        if(value&2) m->active_high_writes++;
        m->latch[pin]=value&2;
    } else {
        /* present is a capability/status bit in the model, not writable. */
        m->cfg[pin]=(value&~ZHD_PRESENT)|(m->initial[pin]&ZHD_PRESENT);
        if(m->cfg_fault && (value&ZHD_OE)) m->cfg[pin]&=~ZHD_OE;
    }
}
static void delay(void *p,unsigned n)
{ struct mock *m=p; m->elapsed+=n; if(n>m->max_delay) m->max_delay=n; }
static bool cancelled(void *p)
{ struct mock *m=p; return m->cancel && m->bus->clocks>=5; }
static void fresh(struct mock *m,struct zhd_bus *b)
{
    memset(m,0,sizeof(*m)); memset(b,0,sizeof(*b));
    m->bus=b; m->cfg[0]=m->cfg[1]=m->initial[0]=m->initial[1]=1; m->reply=0x24;
    b->io=(struct zhd_io){.ctx=m,.read=read_pin,.write=write_pin,.delay_us=delay,.cancelled=cancelled};
}
static void check_restored(struct mock *m,struct zhd_bus *b)
{
    CHECK(b->restored);
    CHECK(m->cfg[0]==m->initial[0] && m->cfg[1]==m->initial[1]);
    CHECK(m->latch[0]==0 && m->latch[1]==0 && m->active_high_writes==0);
    CHECK(m->elapsed<2000 && m->max_delay==5);
}
int main(void)
{
    CHECK(zhd_cfg(0x801,0,true)==0x1a00);
    CHECK(zhd_cfg(0x801,0,false)==0x1800);
    CHECK(zhd_cfg(1,3,true)==0x203 && zhd_cfg(1,3,false)==3);
    /* Exercise every combination of low control, status/owner/reserved bits. */
    for(uint32_t s=0;s<0x10000;s++) {
        uint32_t v=zhd_cfg(s,3,true);
        CHECK((v&ZHD_FIELDS)==0x203);
        CHECK((v&~(ZHD_FIELDS|ZHD_APPS))==(s&~(ZHD_FIELDS|ZHD_APPS)));
        CHECK(!(s&ZHD_PRESENT) || (v&ZHD_APPS));
    }
    struct mock m; struct zhd_bus b; uint8_t value=0;
    for(unsigned addr=0;addr<2;addr++) for(unsigned reg=0;reg<2;reg++) for(unsigned reply=0;reply<256;reply++) {
        fresh(&m,&b); m.reply=(uint8_t)reply;
        uint8_t a=addr?0x58:0x5a,r=reg?0x64:0;
        CHECK(zhd_read_id_byte(&b,a,r,&value)); CHECK(value==reply);
        CHECK(b.acks==7 && b.clocks==36);
        CHECK(b.tx_echo[0]==(a<<1) && b.tx_echo[1]==r && b.tx_echo[2]==((a<<1)|1));
        check_restored(&m,&b);
    }
    /* Same exact bus implementation can claim an EGPIO-present GPIO, if one
     * were measured, while restoring its original owner after the transfer. */
    fresh(&m,&b); m.cfg[0]=m.initial[0]=0x801; m.cfg[1]=m.initial[1]=0x801;
    CHECK(zhd_read_id_byte(&b,0x58,0,&value)); check_restored(&m,&b);
    const enum zhd_phase phases[]={ZHD_ADDR_W,ZHD_REG,ZHD_ADDR_R};
    const enum zhd_error errors[]={ZHD_NACK_ADDR_W,ZHD_NACK_REG,ZHD_NACK_ADDR_R};
    for(unsigned i=0;i<3;i++) {
        fresh(&m,&b); m.nack=phases[i]; value=0xee;
        CHECK(!zhd_read_id_byte(&b,0x5a,0,&value)); CHECK(value==0xee);
        CHECK(b.error==errors[i] && b.fault_phase==phases[i] && b.fault_slot==8);
        CHECK(b.acks==((1u<<i)-1) && b.clocks==9*(i+1)); check_restored(&m,&b);
    }
    fresh(&m,&b); m.stuck_clock=true;
    CHECK(!zhd_read_id_byte(&b,0x58,0,&value)); CHECK(b.error==ZHD_SCL_TIMEOUT && b.stretches==100); check_restored(&m,&b);
    fresh(&m,&b); m.stuck_sda_low=true;
    CHECK(!zhd_read_id_byte(&b,0x58,0,&value)); CHECK(b.error==ZHD_IDLE_LOW && b.clocks==0); check_restored(&m,&b);
    fresh(&m,&b); m.stuck_sda_high=true;
    CHECK(!zhd_read_id_byte(&b,0x58,0,&value)); CHECK(b.error==ZHD_LOW_FAILED); check_restored(&m,&b);
    fresh(&m,&b); m.cfg_fault=true;
    CHECK(!zhd_read_id_byte(&b,0x58,0,&value)); CHECK(b.error==ZHD_CFG); check_restored(&m,&b);
    fresh(&m,&b); m.tx_fault=true;
    CHECK(!zhd_read_id_byte(&b,0x58,0,&value)); CHECK(b.error==ZHD_TX_MISMATCH && b.fault_slot==0); check_restored(&m,&b);
    fresh(&m,&b); m.cancel=true;
    CHECK(!zhd_read_id_byte(&b,0x58,0,&value)); CHECK(b.error==ZHD_CANCELLED && b.clocks==5); check_restored(&m,&b);
    fresh(&m,&b); m.restore_fault=true;
    CHECK(!zhd_read_id_byte(&b,0x58,0,&value)); CHECK(b.error==ZHD_RESTORE_FAILED && !b.restored);
    for(unsigned a=0;a<128;a++) if(a!=0x58 && a!=0x5a) {
        fresh(&m,&b); CHECK(!zhd_read_id_byte(&b,(uint8_t)a,0,&value)); CHECK(m.writes==0 && b.error==ZHD_POLICY);
    }
    for(unsigned r=0;r<256;r++) if(r!=0 && r!=0x64) {
        fresh(&m,&b); CHECK(!zhd_read_id_byte(&b,0x58,(uint8_t)r,&value)); CHECK(m.writes==0 && b.error==ZHD_POLICY);
    }
    printf("PASS %u assertions: EGPIO RMW, ID-only bytes, ACK phases, open-drain, restore/error paths; HOST MODEL ONLY\n",checks);
    return 0;
}
