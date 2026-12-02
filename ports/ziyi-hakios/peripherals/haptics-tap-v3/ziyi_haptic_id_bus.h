/* ID-only GPIO/I2C diagnostic. No chip write-data API exists here.
 * Transport adapted from HakiOS 8851317 (APSL-2.0).
 * Board register facts: MiCode 24856283d18328b8473cd10991c15749b88d7bf9,
 * pinctrl-diwali.h and pinctrl-msm.c. No alternative pin/address scan.
 */
#ifndef ZIYI_HAPTIC_ID_BUS_H
#define ZIYI_HAPTIC_ID_BUS_H
#include <stdint.h>
#include <stdbool.h>

#define ZHD_PRESENT (1u<<11)
#define ZHD_APPS    (1u<<12)
#define ZHD_OE      (1u<<9)
#define ZHD_FIELDS  0x3ffu /* pull, mux, drive, OE; preserve all other bits */
enum { ZHD_SDA, ZHD_SCL };
enum zhd_phase { ZHD_IDLE, ZHD_START, ZHD_ADDR_W, ZHD_REG,
                 ZHD_RESTART, ZHD_ADDR_R, ZHD_DATA, ZHD_STOP, ZHD_RESTORE };
enum zhd_error { ZHD_OK, ZHD_CANCELLED, ZHD_CFG, ZHD_LATCH, ZHD_IDLE_LOW,
                 ZHD_LOW_FAILED, ZHD_SCL_TIMEOUT, ZHD_TX_MISMATCH,
                 ZHD_NACK_ADDR_W, ZHD_NACK_REG, ZHD_NACK_ADDR_R,
                 ZHD_RESTORE_FAILED, ZHD_POLICY };
struct zhd_io {
    void *ctx;
    uint32_t (*read)(void *,unsigned,unsigned);
    void (*write)(void *,unsigned,unsigned,uint32_t);
    void (*delay_us)(void *,unsigned);
    bool (*cancelled)(void *);
};
struct zhd_bus {
    struct zhd_io io;
    uint32_t saved_cfg[2],saved_io[2],fault_cfg[2],fault_io[2];
    enum zhd_error error;
    enum zhd_phase phase,fault_phase;
    unsigned slot,fault_slot,clocks,stretches,acks;
    uint8_t tx_echo[3],rx,address,reg;
    bool restored,started;
};
/* Matches msm_pinmux_set_mux: EGPIO-present pins must be claimed by APPS.
 * In particular saved reset cfg0x801 -> GPIO output/no-pull cfg0x1a00,
 * not legacy 0x200 (or its readback0xa00 with present bit hardwired). */
static inline uint32_t zhd_cfg(uint32_t saved,unsigned pull,bool output)
{
    uint32_t v=(saved&~ZHD_FIELDS)|(pull&3u)|(output?ZHD_OE:0);
    if (saved&ZHD_PRESENT) v|=ZHD_APPS;
    return v;
}
static inline uint32_t zhd_cfg_mask(uint32_t saved)
{ return ZHD_FIELDS|((saved&ZHD_PRESENT)?ZHD_APPS:0); }
static inline uint32_t zhd_rd(struct zhd_bus *b,unsigned p,unsigned off)
{ return b->io.read(b->io.ctx,p,off); }
static inline void zhd_wr(struct zhd_bus *b,unsigned p,unsigned off,uint32_t v)
{ b->io.write(b->io.ctx,p,off,v); }
static inline void zhd_delay(struct zhd_bus *b,unsigned n)
{ b->io.delay_us(b->io.ctx,n); }
static inline bool zhd_fail(struct zhd_bus *b,enum zhd_error e)
{
    if (!b->error) {
        b->error=e; b->fault_phase=b->phase; b->fault_slot=b->slot;
        for(unsigned p=0;p<2;p++) { b->fault_cfg[p]=zhd_rd(b,p,0); b->fault_io[p]=zhd_rd(b,p,4); }
    }
    return false;
}
static inline bool zhd_line(struct zhd_bus *b,unsigned p,bool release)
{
    uint32_t cfg=zhd_cfg(b->saved_cfg[p],3,!release);
    /* SDA/SCL are NEVER driven high; latch stays zero even on release. */
    zhd_wr(b,p,4,0); zhd_wr(b,p,0,cfg);
    uint32_t back=zhd_rd(b,p,0),io=zhd_rd(b,p,4);
    if ((back&zhd_cfg_mask(b->saved_cfg[p]))!=(cfg&zhd_cfg_mask(b->saved_cfg[p])))
        return zhd_fail(b,ZHD_CFG);
    if (io&2) return zhd_fail(b,ZHD_LATCH);
    return true;
}
static inline bool zhd_low(struct zhd_bus *b,unsigned p)
{
    if (!zhd_line(b,p,false)) return false;
    zhd_delay(b,5);
    return !(zhd_rd(b,p,4)&1) || zhd_fail(b,ZHD_LOW_FAILED);
}
static inline bool zhd_high_clock(struct zhd_bus *b)
{
    if (!zhd_line(b,ZHD_SCL,true)) return false;
    for (unsigned i=0;i<100;i++) {
        if (zhd_rd(b,ZHD_SCL,4)&1) return true;
        b->stretches++; zhd_delay(b,5);
    }
    return zhd_fail(b,ZHD_SCL_TIMEOUT);
}
static inline bool zhd_start(struct zhd_bus *b)
{
    if (!zhd_line(b,ZHD_SDA,true) || !zhd_high_clock(b)) return false;
    zhd_delay(b,5);
    if (!(zhd_rd(b,ZHD_SDA,4)&1)) return zhd_fail(b,ZHD_IDLE_LOW);
    b->started=true;
    return zhd_low(b,ZHD_SDA) && zhd_low(b,ZHD_SCL);
}
static inline bool zhd_bit(struct zhd_bus *b,bool release,bool *in)
{
    if (b->io.cancelled(b->io.ctx)) return zhd_fail(b,ZHD_CANCELLED);
    if (release) { if (!zhd_line(b,ZHD_SDA,true)) return false; }
    else if (!zhd_low(b,ZHD_SDA)) return false;
    zhd_delay(b,5);
    if (!zhd_high_clock(b)) return false;
    b->clocks++; zhd_delay(b,5); *in=(zhd_rd(b,ZHD_SDA,4)&1)!=0;
    return zhd_low(b,ZHD_SCL);
}
static inline bool zhd_send(struct zhd_bus *b,uint8_t v,unsigned index,enum zhd_error nack)
{
    bool in=false; b->tx_echo[index]=0;
    for (unsigned i=0;i<8;i++) {
        b->slot=i;
        bool out=((v>>(7-i))&1)!=0;
        if (!zhd_bit(b,out,&in)) return false;
        b->tx_echo[index]=(uint8_t)((b->tx_echo[index]<<1)|in);
        if (out!=in) return zhd_fail(b,ZHD_TX_MISMATCH);
    }
    b->slot=8;
    if (!zhd_bit(b,true,&in)) return false;
    if (in) return zhd_fail(b,nack);
    b->acks|=1u<<index; return true;
}
static inline bool zhd_finish(struct zhd_bus *b)
{
    /* Try a bounded STOP after any START. Always restore even if bus is stuck. */
    if (b->started) {
        b->phase=ZHD_STOP; b->slot=0;
        bool low=zhd_low(b,ZHD_SDA),clk=zhd_high_clock(b);
        zhd_delay(b,5); bool release=zhd_line(b,ZHD_SDA,true); zhd_delay(b,5);
        (void)low; (void)clk; (void)release;
    }
    b->phase=ZHD_RESTORE;
    for(unsigned p=0;p<2;p++) zhd_wr(b,p,4,b->saved_io[p]&2);
    for(unsigned p=0;p<2;p++) zhd_wr(b,p,0,b->saved_cfg[p]);
    b->restored=true;
    for(unsigned p=0;p<2;p++) {
        if (zhd_rd(b,p,0)!=b->saved_cfg[p] ||
            (zhd_rd(b,p,4)&2)!=(b->saved_io[p]&2)) b->restored=false;
    }
    if (!b->restored) zhd_fail(b,ZHD_RESTORE_FAILED);
    return !b->error;
}
/* Only ID0x00 and, after a qualified-family ID, EFRD9=0x64 are allowed.
 * A transaction transmits register INDEX, never register DATA/GO/softreset. */
static inline bool zhd_read_id_byte(struct zhd_bus *b,uint8_t address,uint8_t reg,uint8_t *value)
{
    b->error=ZHD_OK; b->phase=b->fault_phase=ZHD_IDLE; b->slot=b->fault_slot=0;
    b->clocks=b->stretches=b->acks=0; b->started=b->restored=false;
    b->rx=b->tx_echo[0]=b->tx_echo[1]=b->tx_echo[2]=0;
    b->address=address; b->reg=reg;
    for(unsigned p=0;p<2;p++) {
        b->saved_cfg[p]=zhd_rd(b,p,0); b->saved_io[p]=zhd_rd(b,p,4);
        b->fault_cfg[p]=b->fault_io[p]=0;
    }
    if ((address!=0x5a && address!=0x58) || (reg!=0 && reg!=0x64))
        return zhd_fail(b,ZHD_POLICY);
    if (b->io.cancelled(b->io.ctx)) return zhd_fail(b,ZHD_CANCELLED);
    bool ok=zhd_line(b,ZHD_SDA,true) && zhd_high_clock(b);
    zhd_delay(b,5);
    if (ok && (!(zhd_rd(b,ZHD_SDA,4)&1) || !(zhd_rd(b,ZHD_SCL,4)&1))) ok=zhd_fail(b,ZHD_IDLE_LOW);
    b->phase=ZHD_START;
    if(ok) ok=zhd_start(b);
    b->phase=ZHD_ADDR_W;
    if(ok) ok=zhd_send(b,(uint8_t)(address<<1),0,ZHD_NACK_ADDR_W);
    b->phase=ZHD_REG;
    if(ok) ok=zhd_send(b,reg,1,ZHD_NACK_REG);
    b->phase=ZHD_RESTART;
    if(ok) ok=zhd_start(b);
    b->phase=ZHD_ADDR_R;
    if(ok) ok=zhd_send(b,(uint8_t)((address<<1)|1),2,ZHD_NACK_ADDR_R);
    b->phase=ZHD_DATA;
    for(unsigned i=0;ok && i<8;i++) {
        bool in=false; b->slot=i;
        ok=zhd_bit(b,true,&in); b->rx=(uint8_t)((b->rx<<1)|in);
    }
    if(ok) { bool in=false; b->slot=8; ok=zhd_bit(b,true,&in); } /* master NACK, one byte only */
    bool clean=zhd_finish(b);
    if (ok && clean) *value=b->rx;
    return ok && clean;
}
#endif
