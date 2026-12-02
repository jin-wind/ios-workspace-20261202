/* IMMUTABLE DIAGNOSTIC V2 input: survey-v1 GPIO146 cfg=0x801, ID reads failed.
 * ID/reset ONLY: no waveform loader, chip register-data writer, devfs or service.
 * No EGPIO policy guessed: MiCode pinctrl-msm.c sets bit12 when bit11 is present.
 * Replaces only the v1 driver TU; same init/quiesce symbols, same pins/addresses.
 */
#include <kern/clock.h>
#include <kern/thread.h>
#include <libkern/libkern.h>
#include <machine/machine_routines.h>
#include <pexpert/pexpert.h>
#include <sys/systm.h>
#include "ziyi_haptic_id_bus.h"

extern vm_offset_t ml_io_map(vm_offset_t,vm_size_t);
extern kern_return_t thread_terminate(thread_t);
extern void loader_log_putc(char);

enum { SDA, SCL, IRQ, RESET };
static struct { unsigned pin; vm_offset_t va; } pins[]={{4,0},{5,0},{10,0},{146,0}};
static bool leaving,claimed;
static uint32_t reset_saved_cfg,reset_saved_io,reset_owned_cfg,stage;
static struct zhd_bus bus;

static bool cancelled(__unused void *p) { return __atomic_load_n(&leaving,__ATOMIC_ACQUIRE); }
static void say(const char *format,...) __printflike(1,2);
static void say(const char *format,...)
{
    char text[320]; va_list ap;
    va_start(ap,format); vsnprintf(text,sizeof(text),format,ap); va_end(ap);
    for(const char *c=text;*c;c++) loader_log_putc(*c);
    if(!cancelled(NULL) && ml_get_interrupts_enabled()) printf("%s",text);
}
static uint32_t rd(__unused void *p,unsigned pin,unsigned off)
{
    uint32_t v; vm_offset_t a=pins[pin].va+off;
    __asm__ volatile("ldr %w0, [%1]" : "=r"(v) : "r"(a) : "memory");
    __asm__ volatile("dmb oshld" ::: "memory"); return v;
}
static void wr(__unused void *p,unsigned pin,unsigned off,uint32_t v)
{
    __asm__ volatile("dmb oshst" ::: "memory");
    *(volatile uint32_t *)(pins[pin].va+off)=v;
    __asm__ volatile("dsb osh" ::: "memory");
}
static void us(__unused void *p,unsigned n)
{
    uint64_t delta; nanoseconds_to_absolutetime((uint64_t)n*NSEC_PER_USEC,&delta);
    uint64_t began=mach_absolute_time(); while(mach_absolute_time()-began<delta) { }
}
static uint64_t now_us(void)
{ uint64_t n; absolutetime_to_nanoseconds(mach_absolute_time(),&n); return n/1000; }
static void snapshot(const char *when)
{
    for(unsigned i=0;i<4;i++) if(pins[i].va) {
        uint32_t cfg=rd(NULL,i,0),io=rd(NULL,i,4);
        say("ziyi-haptic-v2: PIN %s pin=%u pa=%#lx cfg=%#x io=%#x mux=%u oe=%u present=%u apps=%u in=%u out=%u\n",
            when,pins[i].pin,0x0f100000UL+pins[i].pin*0x1000UL,cfg,io,(cfg>>2)&15,(cfg>>9)&1,
            (cfg>>11)&1,(cfg>>12)&1,io&1,(io>>1)&1);
    }
}
/* Once APPS claims reset146, leave it low under APPS on exit (not restored).
 * Single raw write path, no sleeps/locks/I2C; usable on panic/loader-return. */
static void hold_reset(void)
{
    if(__atomic_load_n(&claimed,__ATOMIC_ACQUIRE) && pins[RESET].va) {
        wr(NULL,RESET,4,0); wr(NULL,RESET,0,reset_owned_cfg);
    }
}
void hakios_ziyi_haptic_quiesce(void)
{ __atomic_store_n(&leaving,true,__ATOMIC_RELEASE); hold_reset(); }

static bool reset_state(bool high,const char *label)
{
    if(cancelled(NULL)) return false;
    wr(NULL,RESET,4,high?2:0); wr(NULL,RESET,0,reset_owned_cfg);
    if(cancelled(NULL)) { hold_reset(); return false; }
    us(NULL,10);
    uint32_t cfg=rd(NULL,RESET,0),io=rd(NULL,RESET,4),mask=zhd_cfg_mask(reset_saved_cfg);
    bool ok=(cfg&mask)==(reset_owned_cfg&mask) && (io&2)==(high?2u:0u);
    say("ziyi-haptic-v2: RESET %s expected_cfg=%#x mask=%#x back_cfg=%#x io=%#x latch_ok=%u pad=%u\n",
        label,reset_owned_cfg,mask,cfg,io,ok,io&1);
    /* The input pad is evidence, not silently equated to the output latch. */
    return ok;
}
static bool read_byte(uint8_t address,uint8_t reg,uint8_t *value)
{
    uint64_t began=now_us(); bool ok=zhd_read_id_byte(&bus,address,reg,value);
    say("ziyi-haptic-v2: XFER addr=%#x reg=%#x ok=%u error=%u fault_phase=%u fault_bit=%u ackmask=%#x clocks=%u stretches=%u us=%llu restored=%u\n",
        address,reg,ok,bus.error,bus.fault_phase,bus.fault_slot,bus.acks,bus.clocks,bus.stretches,now_us()-began,bus.restored);
    say("ziyi-haptic-v2: BYTES tx_echo=%02x/%02x/%02x rx=%02x (expected %02x/%02x/%02x)\n",
        bus.tx_echo[0],bus.tx_echo[1],bus.tx_echo[2],bus.rx,address<<1,reg,(address<<1)|1);
    if(!ok) say("ziyi-haptic-v2: FAULT_PINS sda_cfg=%#x sda_io=%#x scl_cfg=%#x scl_io=%#x\n",
        bus.fault_cfg[0],bus.fault_io[0],bus.fault_cfg[1],bus.fault_io[1]);
    return ok;
}
static bool probe(void)
{
    static const uint8_t candidates[]={0x5a,0x58};
    for(unsigned i=0;i<2;i++) {
        uint8_t address=candidates[i],id=0xff,again=0xff,ef=0xff;
        if(!read_byte(address,0,&id)) {
            /* Only a measured address-write NACK permits DT fallback.
             * Idle/clock/config/register/read-address failures are NOT NACK. */
            if(bus.error==ZHD_NACK_ADDR_W && bus.restored) continue;
            return false;
        }
        if(!read_byte(address,0,&again) || id!=again) {
            say("ziyi-haptic-v2: ID_UNSTABLE address=%#x first=%#x second=%#x\n",address,id,again);
            return false;
        }
        if(id==0x24) {
            say("ziyi-haptic-v2: ID_MATCH address=%#x chip=AW8624 id=%#x (no motor test)\n",address,id);
            return true;
        }
        if(id==0 && read_byte(address,0x64,&ef) && (ef&0x80) && ((ef&0x41)==0 || (ef&0x41)==1)) {
            say("ziyi-haptic-v2: ID_MATCH address=%#x chip=%s id=%#x efuse=%#x (no motor test)\n",
                address,(ef&0x41)==0?"AW86224/25":"AW86223",id,ef);
            return true;
        }
        say("ziyi-haptic-v2: UNKNOWN_ID address=%#x id=%#x efuse=%#x\n",address,id,ef);
        return false;
    }
    say("ziyi-haptic-v2: BOTH_ADDRESS_WRITE_NACK; reset/rail/order still require evidence, no alternative wires tried\n");
    return false;
}
static void worker(__unused void *p,__unused wait_result_t result)
{
    bool matched=false;
    const char *outcome="map-failed";
    for(unsigned i=0;i<4;i++) {
        pins[i].va=ml_io_map(0x0f100000UL+pins[i].pin*0x1000UL,0x1000);
        if(!pins[i].va) { say("ziyi-haptic-v2: MAP_FAIL pin=%u\n",pins[i].pin); goto done; }
    }
    snapshot("entry");
    bus.io=(struct zhd_io){.read=rd,.write=wr,.delay_us=us,.cancelled=cancelled};
    if(stage==2) {
        reset_saved_cfg=rd(NULL,RESET,0); reset_saved_io=rd(NULL,RESET,4);
        reset_owned_cfg=zhd_cfg(reset_saved_cfg,0,true);
        say("ziyi-haptic-v2: CLAIM reset146 original_cfg=%#x original_io=%#x new_cfg=%#x; EGPIO bit12 follows present bit11\n",
            reset_saved_cfg,reset_saved_io,reset_owned_cfg);
        __atomic_store_n(&claimed,true,__ATOMIC_RELEASE);
        outcome="reset-low-config-or-latch-failed";
        if(!reset_state(false,"LOW")) goto done;
        delay_for_interval(5,NSEC_PER_MSEC);
        snapshot("low+5ms");
        outcome="reset-high-config-or-latch-failed";
        if(!reset_state(true,"HIGH")) goto done;
        delay_for_interval(8,NSEC_PER_MSEC);
        snapshot("high+8ms");
    }
    matched=probe();
    outcome=matched?"id-match":"id-no-match";
done:
    hold_reset();
    if(__atomic_load_n(&claimed,__ATOMIC_ACQUIRE)) {
        us(NULL,10);
        uint32_t cfg=rd(NULL,RESET,0),io=rd(NULL,RESET,4),mask=zhd_cfg_mask(reset_saved_cfg);
        say("ziyi-haptic-v2: CLEANUP reset_low_requested=1 cfg_ok=%u latch_low=%u pad_low=%u cfg=%#x io=%#x; original ownership NOT restored\n",
            (cfg&mask)==(reset_owned_cfg&mask),(io&2)==0,(io&1)==0,cfg,io);
    }
    snapshot("exit-after-reset-low-request");
    say("ziyi-haptic-v2: DONE stage=%u matched=%u outcome=%s transport_error=%u reset_claimed=%u; no chip data writes/GO, no rail writes\n",
        stage,matched,outcome,bus.error,__atomic_load_n(&claimed,__ATOMIC_ACQUIRE));
    thread_terminate(current_thread());
}
void hakios_ziyi_haptic_init(void)
{
    uint32_t ziyi=0; thread_t t;
    if(!PE_parse_boot_argn("ziyi",&ziyi,sizeof(ziyi)) || ziyi!=1 ||
       !PE_parse_boot_argn("ziyi_haptic",&stage,sizeof(stage)) || stage<1 || stage>2) return;
    say("ziyi-haptic-v2: BEGIN ID_ONLY stage=%u reset=146 sda=4 scl=5 irq=10; GPIO146 EGPIO fix, no swapped wires\n",stage);
    if(kernel_thread_start(worker,NULL,&t)==KERN_SUCCESS) thread_deallocate(t);
}
