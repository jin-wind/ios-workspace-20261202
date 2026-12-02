/* ziyi staged stock-RAM / ONE tap. Native prerequisite:
 * adsp-start-haptic-v2: addr0x58, ID0 twice, EFRD9=0xba; reset146 pad0->1->0.
 * Same proven GPIO4/5, reset146 EGPIO ownership; IRQ10 observer only.
 * Stage3 RAM compare, NO GO. Stage4 RAM compare + stock waveform1 at gain0x20.
 * 100ms SYS_CRITICAL timer asserts reset directly; one GO maximum per boot.
 * No PCM endpoint, long loops, f0 sweep, copied trim, rail or storage writes.
 */
#include <kern/clock.h>
#include <kern/thread.h>
#include <kern/timer_call.h>
#include <libkern/libkern.h>
#include <machine/machine_routines.h>
#include <pexpert/pexpert.h>
#include <sys/systm.h>
#include <sys/hakios.input.h>
#include "ziyi_haptic_rw.h"
#include "ziyi_haptic_core.h"

_Static_assert(ZH_MAX_MS==100 && ZH_GAIN_CAP<=0x20,"bounded tap contract");
extern vm_offset_t ml_io_map(vm_offset_t,vm_size_t);
extern kern_return_t thread_terminate(thread_t);
extern void loader_log_putc(char);
enum { SDA,SCL,IRQ,RESET };
static struct { unsigned pin; vm_offset_t va; } pins[]={{4,0},{5,0},{10,0},{146,0}};
static struct zhd_bus bus;
static struct zh_device device;
static uint32_t stage,reset_cfg;
static bool claimed,leaving,profile_ok,guard_ready,guard_armed,guard_fired,go_attempted,timer_initialized;
static uint32_t guard_source;
static uint64_t guard_begin,guard_deadline,guard_actual;
static timer_call_data_t guard_timer;
static unsigned transfers;

static void say(const char *fmt,...) __printflike(1,2);
static void say(const char *fmt,...)
{
    char text[300]; va_list ap;
    va_start(ap,fmt); vsnprintf(text,sizeof(text),fmt,ap); va_end(ap);
    for(const char *p=text;*p;p++) loader_log_putc(*p);
    if(!__atomic_load_n(&leaving,__ATOMIC_ACQUIRE) && ml_get_interrupts_enabled()) printf("%s",text);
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
static void hold_reset(__unused void *p)
{
    if(__atomic_load_n(&claimed,__ATOMIC_ACQUIRE)) { wr(NULL,RESET,4,0); wr(NULL,RESET,0,reset_cfg); }
}
static void expire(unsigned source)
{
    if(__atomic_exchange_n(&guard_armed,false,__ATOMIC_ACQ_REL)) {
        hold_reset(NULL);
        __atomic_store_n(&guard_actual,mach_absolute_time(),__ATOMIC_RELAXED);
        __atomic_store_n(&guard_source,source,__ATOMIC_RELAXED);
        __atomic_store_n(&guard_fired,true,__ATOMIC_RELEASE);
    }
}
static void timer_expire(__unused timer_call_param_t p,__unused timer_call_param_t q)
{ expire(1); } /* IRQ context: only atomic operations + two mapped GPIO writes */
static bool cancelled(__unused void *p)
{
    if(__atomic_load_n(&guard_armed,__ATOMIC_ACQUIRE) && mach_absolute_time()>=guard_deadline) expire(2);
    return __atomic_load_n(&leaving,__ATOMIC_ACQUIRE) || __atomic_load_n(&guard_fired,__ATOMIC_ACQUIRE);
}
static void us(__unused void *p,unsigned n)
{
    uint64_t delta; nanoseconds_to_absolutetime((uint64_t)n*NSEC_PER_USEC,&delta);
    uint64_t began=mach_absolute_time(); while(mach_absolute_time()-began<delta) { }
}
static uint64_t ticks_to_us(uint64_t t)
{ uint64_t n; absolutetime_to_nanoseconds(t,&n); return n/1000; }
static void ms(__unused void *p,unsigned n) { delay_for_interval(n,NSEC_PER_MSEC); }
static uint64_t now_ms(__unused void *p) { return ticks_to_us(mach_absolute_time())/1000; }
static void guard_arm(unsigned duration_ms)
{
    uint64_t delta; nanoseconds_to_absolutetime((uint64_t)duration_ms*NSEC_PER_MSEC,&delta);
    __atomic_store_n(&guard_fired,false,__ATOMIC_RELEASE);
    __atomic_store_n(&guard_source,0,__ATOMIC_RELAXED);
    __atomic_store_n(&guard_actual,0,__ATOMIC_RELAXED);
    guard_begin=mach_absolute_time(); guard_deadline=guard_begin+delta;
    __atomic_store_n(&guard_armed,true,__ATOMIC_RELEASE);
    (void)timer_call_enter(&guard_timer,guard_deadline,TIMER_CALL_SYS_CRITICAL);
}
static void guard_cancel(void)
{
    __atomic_store_n(&guard_armed,false,__ATOMIC_RELEASE);
    if(timer_initialized) (void)timer_call_cancel(&guard_timer);
}
void hakios_ziyi_haptic_quiesce(void)
{
    __atomic_store_n(&leaving,true,__ATOMIC_RELEASE);
    __atomic_store_n(&guard_armed,false,__ATOMIC_RELEASE);
    hold_reset(NULL); /* no timer lock/cancel/printf in panic/loader-return path */
}
static bool guard_selftest(void)
{
    /* Prove this kernel's timer callback runs BEFORE releasing reset or GO.
     * Poll fallback cannot pass this test. Motor is held reset-low throughout. */
    guard_arm(5); ms(NULL,10);
    bool fired=__atomic_load_n(&guard_fired,__ATOMIC_ACQUIRE);
    unsigned source=__atomic_load_n(&guard_source,__ATOMIC_RELAXED);
    uint64_t at=__atomic_load_n(&guard_actual,__ATOMIC_RELAXED);
    guard_cancel();
    bool ok=fired && source==1 && at>=guard_deadline && at-guard_begin<=
        (guard_deadline-guard_begin)*4 && (rd(NULL,RESET,4)&3)==0;
    say("ziyi-haptic-v3: GUARD_SELFTEST ok=%u fired=%u source=%u elapsed_us=%llu reset_io=%#x\n",
        ok,fired,source,at? ticks_to_us(at-guard_begin):0,rd(NULL,RESET,4));
    __atomic_store_n(&guard_fired,false,__ATOMIC_RELEASE);
    __atomic_store_n(&guard_source,0,__ATOMIC_RELAXED);
    __atomic_store_n(&guard_actual,0,__ATOMIC_RELAXED);
    return ok;
}
static void xfer_error(uint8_t a,uint8_t r)
{
    say("ziyi-haptic-v3: XFER_FAIL addr=%#x reg=%#x error=%u phase=%u bit=%u ack=%#x clocks=%u restored=%u\n",
        a,r,bus.error,bus.fault_phase,bus.fault_slot,bus.acks,bus.clocks,bus.restored);
}
static bool get(__unused void *p,uint8_t a,uint8_t r,uint8_t *v,unsigned n)
{
    if(n!=1 || !zht_read_policy(r) || cancelled(NULL)) return false;
    if(a!=0x58) return false; /* already measured; no fallback scan in the write-capable profile */
    bool ok=zht_transfer(&bus,a,r,v,true); transfers++;
    if(!ok) xfer_error(a,r);
    return ok;
}
static bool put(__unused void *p,uint8_t a,uint8_t r,const uint8_t *v,unsigned n)
{
    if(!profile_ok || n!=1 || a!=0x58 || !zht_write_policy(r,*v) || cancelled(NULL)) return false;
    if(r==0x09 && *v==1) {
        if(!zht_go_eligible(stage,device.ready,guard_ready,go_attempted)) return false;
        go_attempted=true;
        /* Arm before the GO transaction, so bus time counts inside 100ms. */
        guard_arm(ZH_MAX_MS);
    }
    uint8_t value=*v;
    bool ok=zht_transfer(&bus,a,r,&value,false); transfers++;
    if(!ok) { xfer_error(a,r); hold_reset(NULL); }
    return ok;
}
static void event(__unused void *p,const char *s,uint32_t a,uint32_t b)
{ say("ziyi-haptic-v3: %s a=%#x b=%#x\n",s,a,b); }
static bool verify_profile(void)
{
    uint8_t id0=0xff,id1=0xff,ef0=0xff,ef1=0xff;
    if(!get(NULL,0x58,0,&id0,1) || !get(NULL,0x58,0,&id1,1)) return false;
    /* Do not interpret 0x64 on a different chip map. */
    if(id0==0 && id1==0 && (!get(NULL,0x58,0x64,&ef0,1) || !get(NULL,0x58,0x64,&ef1,1))) return false;
    bool ok=zht_native_profile(0x58,id0,id1,ef0,ef1);
    say("ziyi-haptic-v3: PROFILE_READ addr=0x58 ids=%#x/%#x efuses=%#x/%#x match=%u\n",id0,id1,ef0,ef1,ok);
    if(ok) { device.address=0x58; device.chip=ZH_AW86224_5; device.id=0; device.efuse=ef0; }
    return ok;
}
static bool reset_high(void)
{
    if(cancelled(NULL)) return false;
    wr(NULL,RESET,4,2); wr(NULL,RESET,0,reset_cfg);
    if(cancelled(NULL)) { hold_reset(NULL); return false; }
    ms(NULL,8);
    uint32_t cfg=rd(NULL,RESET,0),io=rd(NULL,RESET,4);
    bool ok=cfg==reset_cfg && (io&3)==3;
    say("ziyi-haptic-v3: RESET_HIGH cfg=%#x io=%#x verified=%u\n",cfg,io,ok);
    return ok;
}
static void worker(__unused void *p,__unused wait_result_t result)
{
    const char *outcome="map-failed"; bool ram_ok=false,pulse_ok=false;
    for(unsigned i=0;i<4;i++) {
        pins[i].va=ml_io_map(0x0f100000UL+pins[i].pin*0x1000UL,0x1000);
        if(!pins[i].va) goto done;
        say("ziyi-haptic-v3: PIN entry pin=%u cfg=%#x io=%#x\n",pins[i].pin,rd(NULL,i,0),rd(NULL,i,4));
    }
    timer_call_setup(&guard_timer,timer_expire,NULL); timer_initialized=true;
    bus.io=(struct zhd_io){.read=rd,.write=wr,.delay_us=us,.cancelled=cancelled};
    device.io=(struct zh_io){.read=get,.write=put,.wait_ms=ms,.now_ms=now_ms,.kill=hold_reset,.log=event};
    reset_cfg=zhd_cfg(rd(NULL,RESET,0),0,true);
    __atomic_store_n(&claimed,true,__ATOMIC_RELEASE); hold_reset(NULL); ms(NULL,5);
    outcome="reset-low-verify-failed";
    if(rd(NULL,RESET,0)!=reset_cfg || (rd(NULL,RESET,4)&3)!=0) goto done;
    if(stage==4) { outcome="guard-selftest-failed"; if(!(guard_ready=guard_selftest())) goto done; }
    outcome="reset-high-verify-failed"; if(!reset_high()) goto done;
    outcome="id-gate-failed";
    if(!verify_profile()) goto done;
    profile_ok=true; device.may_write=true;
    say("ziyi-haptic-v3: EXACT_PROFILE_PASS addr=0x58 id=0 efuse=0xba twice; family AW86224/25\n");
    uint64_t size=0;
    const uint8_t *fw=hakios_wifi_file("ziyi-aw8622x_haptic.bin",&size);
    outcome="stock-ram-verify-failed";
    if(!(ram_ok=zh_prepare(&device,fw,(size_t)size))) goto done;
    outcome="ram-verified-no-go";
    if(stage==4) {
        outcome="tap-failed";
        pulse_ok=zh_play_once(&device,1);
        if(pulse_ok && mach_absolute_time()<guard_deadline && !__atomic_load_n(&guard_fired,__ATOMIC_ACQUIRE))
            outcome="tap-controller-cycle-passed";
        else pulse_ok=false;
    }
done:
    /* Assert reset FIRST; cancel an outstanding timer only on the normal thread. */
    hold_reset(NULL); guard_cancel();
    bool fired=__atomic_load_n(&guard_fired,__ATOMIC_ACQUIRE);
    uint64_t at=__atomic_load_n(&guard_actual,__ATOMIC_RELAXED);
    say("ziyi-haptic-v3: DONE stage=%u outcome=%s ram=%u pulse=%u go_attempted=%u states=%#x transfers=%u\n",
        stage,outcome,ram_ok,pulse_ok,go_attempted,device.states_seen,transfers);
    say("ziyi-haptic-v3: GUARD fired=%u source=%u elapsed_us=%llu target_ms=100; one-shot only, physical motion not asserted\n",
        fired,__atomic_load_n(&guard_source,__ATOMIC_RELAXED),at?ticks_to_us(at-guard_begin):0);
    if(__atomic_load_n(&claimed,__ATOMIC_ACQUIRE)) {
        us(NULL,10);
        say("ziyi-haptic-v3: CLEANUP reset_cfg=%#x reset_io=%#x sda_cfg=%#x sda_io=%#x scl_cfg=%#x scl_io=%#x; ownership NOT restored\n",
            rd(NULL,RESET,0),rd(NULL,RESET,4),rd(NULL,SDA,0),rd(NULL,SDA,4),rd(NULL,SCL,0),rd(NULL,SCL,4));
    }
    thread_terminate(current_thread());
}
void hakios_ziyi_haptic_init(void)
{
    uint32_t ziyi=0; thread_t t;
    if(!PE_parse_boot_argn("ziyi",&ziyi,sizeof(ziyi)) || ziyi!=1 ||
        !PE_parse_boot_argn("ziyi_haptic",&stage,sizeof(stage)) || (stage!=3 && stage!=4)) return;
    say("ziyi-haptic-v3: BEGIN stage=%u stock-RAM/one-tap ONLY; gain<=0x20 deadline100ms; no persistent service\n",stage);
    if(kernel_thread_start(worker,NULL,&t)==KERN_SUCCESS) thread_deallocate(t);
}
