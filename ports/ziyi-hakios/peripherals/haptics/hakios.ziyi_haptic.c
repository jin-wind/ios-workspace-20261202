/* ziyi haptic: staged ID -> reset/ID -> RAM verify -> one tap -> PCM service.
 * Reuses HakiOS 8851317 software-I2C and /dev/hakios-haptic contract, APSL-2.0.
 * Exact board evidence: live /soc/i2c@984000/awinic_haptic@58 and
 * MiCode pinctrl-diwali.h REG_BASE=0x100000, REG_SIZE=0x1000.
 * No QUP/GCC/PMIC/SMMU/storage access. IRQ GPIO10 is only observed.
 */
#include <kern/clock.h>
#include <kern/thread.h>
#include <libkern/libkern.h>
#include <machine/machine_routines.h>
#include <pexpert/pexpert.h>
#include <miscfs/devfs/devfs.h>
#include <sys/conf.h>
#include <sys/systm.h>
#include <sys/uio.h>
#include <sys/errno.h>
#include <sys/hakios.input.h>
#include "ziyi_haptic_core.h"

/* First integration defaults to ID/reset ONLY. Explicit per-file opt-in is
 * required to include the later RAM/actuation stages in a native test plan. */
#ifndef ZIYI_HAPTIC_MAX_STAGE
#define ZIYI_HAPTIC_MAX_STAGE 2
#endif

extern vm_offset_t ml_io_map(vm_offset_t, vm_size_t);
extern kern_return_t thread_terminate(thread_t);
extern void loader_log_putc(char);

/* Four independent 4K windows, not another mapping of the entire TLMM. */
static struct { unsigned pin; vm_offset_t va; } pins[] = {{4,0},{5,0},{10,0},{146,0}};
enum { SDA, SCL, IRQ, RESET };
static struct zh_device device;
static uint32_t level;
static bool claimed, ready;
static uint32_t reset_cfg, reset_io;
static bool leaving; /* accessed atomically: also used from panic/loader return */
static uint64_t sample, frames;

static bool exiting(void) { return __atomic_load_n(&leaving, __ATOMIC_ACQUIRE); }
static void say(const char *s, uint32_t a, uint32_t b)
{
    char line[192];
    snprintf(line,sizeof(line),"ziyi-haptic: %s a=%#x b=%#x\n",s,a,b);
    for (const char *p=line; *p; ++p) loader_log_putc(*p);
    if (!exiting() && ml_get_interrupts_enabled()) printf("%s",line);
}
static uint32_t rd(unsigned p, unsigned off)
{
    uint32_t v; vm_offset_t a=pins[p].va+off;
    __asm__ volatile("ldr %w0, [%1]" : "=r"(v) : "r"(a) : "memory");
    __asm__ volatile("dmb oshld" ::: "memory"); return v;
}
static void wr(unsigned p, unsigned off, uint32_t v)
{
    __asm__ volatile("dmb oshst" ::: "memory");
    *(volatile uint32_t *)(pins[p].va+off)=v;
    __asm__ volatile("dsb osh" ::: "memory");
}
static void us(unsigned n)
{
    uint64_t delta; nanoseconds_to_absolutetime((uint64_t)n*NSEC_PER_USEC,&delta);
    uint64_t start=mach_absolute_time();
    while (mach_absolute_time()-start<delta) { }
}
static void sleep_ms(__unused void *p, unsigned n) { delay_for_interval(n,NSEC_PER_MSEC); }
static uint64_t now_us(void)
{ uint64_t n; absolutetime_to_nanoseconds(mach_absolute_time(),&n); return n/1000; }
static uint64_t now_ms(__unused void *p) { return now_us()/1000; }
static void line(unsigned p, bool high)
{ wr(p,4,0); wr(p,0,3u|(high?0:1u<<9)); } /* open drain, 2mA, pull-up */
static bool high(unsigned p) { return (rd(p,4)&1)!=0; }
static bool scl_high(void)
{
    line(SCL,true);
    for (unsigned i=0;i<100;i++) { if (high(SCL)) return true; us(5); }
    return false;
}
static bool start(void)
{
    line(SDA,true); if (!scl_high()) return false; us(5);
    line(SDA,false); us(5); line(SCL,false); us(5); return true;
}
static bool stop(void)
{
    line(SDA,false); us(5); bool ok=scl_high(); us(5); line(SDA,true); us(5); return ok;
}
static bool bit(bool out, bool *in)
{
    if (exiting()) return false;
    line(SDA,out); us(5); if (!scl_high()) return false;
    us(5); *in=high(SDA); line(SCL,false); return true;
}
static bool byte_out(uint8_t v)
{
    bool in=false;
    for (int i=7;i>=0;i--) if (!bit(((v>>i)&1)!=0,&in)) return false;
    return bit(true,&in) && !in;
}
static bool byte_in(uint8_t *v, bool more)
{
    bool in=false; *v=0;
    for (unsigned i=0;i<8;i++) { if (!bit(true,&in)) return false; *v=(uint8_t)((*v<<1)|in); }
    return bit(!more,&in);
}
static bool transfer(uint8_t address, uint8_t reg, uint8_t *in, const uint8_t *out, unsigned n)
{
    if (exiting() || !n || n>32 || (address!=0x58 && address!=0x5a)) return false;
    uint32_t cfg[2]={rd(SDA,0),rd(SCL,0)}, io[2]={rd(SDA,4),rd(SCL,4)};
    line(SDA,true); bool ok=scl_high(); us(5);
    bool started=false;
    ok=ok && high(SDA) && high(SCL);
    if (ok) { started=true; ok=start() && byte_out((uint8_t)(address<<1)) && byte_out(reg); }
    if (ok && in) ok=start() && byte_out((uint8_t)((address<<1)|1));
    for (unsigned i=0;ok && i<n;i++) ok=in?byte_in(&in[i],i+1<n):byte_out(out[i]);
    if (started) { bool stopped=stop(); ok=ok && stopped; }
    /* Even a NACK/stretch timeout restores the pinmux/latches; no recovery pulses. */
    wr(SDA,4,io[0]&2); wr(SCL,4,io[1]&2); wr(SDA,0,cfg[0]); wr(SCL,0,cfg[1]);
    return ok;
}
static bool get(__unused void *p,uint8_t a,uint8_t r,uint8_t *v,unsigned n)
{ return transfer(a,r,v,NULL,n); }
static bool put(__unused void *p,uint8_t a,uint8_t r,const uint8_t *v,unsigned n)
{ return level>=3 && claimed && transfer(a,r,NULL,v,n); }
static void kill(__unused void *p)
{ if (__atomic_load_n(&claimed,__ATOMIC_ACQUIRE) && pins[RESET].va) { wr(RESET,4,0); wr(RESET,0,1u<<9); } }
static void log_event(__unused void *p,const char *s,uint32_t a,uint32_t b) { say(s,a,b); }

/* Panic/return hook: no sleeps, allocations or I2C; cannot deadlock the worker. */
void hakios_ziyi_haptic_quiesce(void)
{
    __atomic_store_n(&leaving,true,__ATOMIC_RELEASE);
    kill(NULL);
    /* Do NOT restore an original high reset on shutdown: keep the motor inert. */
}

/* The audio callback only consumes PCM and publishes one atomic sample. No I2C. */
static int pcm_write(__unused dev_t d,struct uio *u,__unused int flags)
{
    int16_t pcm[256]; user_ssize_t bytes_left=uio_resid(u);
    if (!__atomic_load_n(&ready,__ATOMIC_ACQUIRE) || exiting()) return ENXIO;
    if ((bytes_left&1) || bytes_left<0 || bytes_left>65536) return EINVAL;
    while (uio_resid(u)>0) {
        unsigned n=(unsigned)MIN(uio_resid(u),(user_ssize_t)sizeof(pcm));
        int err=uiomove((caddr_t)pcm,(int)n,u); if (err) return err;
        unsigned peak=0;
        for (unsigned i=0;i<n/2;i++) { unsigned v=pcm[i]<0?(unsigned)-(int)pcm[i]:(unsigned)pcm[i]; if(v>peak) peak=v; }
        __atomic_store_n(&sample,(now_us()<<16)|peak,__ATOMIC_RELEASE);
        __atomic_fetch_add(&frames,n/2,__ATOMIC_RELAXED);
    }
    return 0;
}
static int pcm_open(__unused dev_t d,__unused int f,__unused int t,__unused struct proc *p)
{ return __atomic_load_n(&ready,__ATOMIC_ACQUIRE) && !exiting()?0:ENXIO; }
static int pcm_close(__unused dev_t d,__unused int f,__unused int t,__unused struct proc *p)
{ __atomic_store_n(&sample,0,__ATOMIC_RELEASE); return 0; }
static const struct cdevsw pcm_cdevsw={
    .d_open=pcm_open,.d_close=pcm_close,.d_read=eno_rdwrt,.d_write=pcm_write,
    .d_ioctl=eno_ioctl,.d_stop=eno_stop,.d_reset=eno_reset,.d_select=eno_select,
    .d_mmap=eno_mmap,.d_strategy=eno_strat,.d_type=0
};
static void serve(void)
{
    int major=cdevsw_add(-1,&pcm_cdevsw);
    __atomic_store_n(&ready,true,__ATOMIC_RELEASE);
    if (major<0 || !devfs_make_node(makedev(major,0),DEVFS_CHAR,UID_ROOT,GID_WHEEL,0666,"hakios-haptic")) {
        if (major>=0) cdevsw_remove(major,&pcm_cdevsw);
        __atomic_store_n(&ready,false,__ATOMIC_RELEASE); kill(NULL); return;
    }
    say("PCM_ENDPOINT_READY (NOT a physical vibration PASS)",ZH_MAX_MS,ZH_GAIN_CAP);
    bool playing=false,consumed=false; uint64_t began=0,rest=0; unsigned events=0;
    while (!exiting() && !device.error) {
        uint64_t now=now_us(), s=__atomic_load_n(&sample,__ATOMIC_ACQUIRE);
        unsigned peak=(unsigned)(s&0xffff);
        bool active=peak>256 && now-(s>>16)<30000;
        if (!active) consumed=false;
        if (playing) {
            uint8_t state=0;
            if (!zh_poll(&device,&state)) break;
            if (!active || now-began>=ZH_MAX_MS*1000 || state==0) {
                if (!zh_stop(&device)) break;
                playing=false; rest=now+ZH_MAX_MS*1000;
            }
        } else if (active && !consumed && now>=rest) {
            /* Bounded one-shot waveform 1 only. Never loop indefinitely on PCM. */
            uint8_t gain=(uint8_t)MAX(1u,MIN(ZH_GAIN_CAP,peak*ZH_GAIN_CAP/32768u));
            if (!zh_start(&device,1,false,gain)) break;
            playing=true; consumed=true; began=now;
            if (events++<24) say("PCM_TAP_SUBMITTED",peak,gain);
        }
        sleep_ms(NULL,4);
    }
    __atomic_store_n(&ready,false,__ATOMIC_RELEASE);
    kill(NULL);
}
static void worker(__unused void *p,__unused wait_result_t r)
{
    for (unsigned i=0;i<4;i++) {
        pins[i].va=ml_io_map(0x0f100000UL+0x1000UL*pins[i].pin,0x1000);
        if (!pins[i].va) goto done;
        say("PIN cfg/io",(pins[i].pin<<16)|rd(i,0),rd(i,4));
    }
    device.io=(struct zh_io){.read=get,.write=put,.wait_ms=sleep_ms,.now_ms=now_ms,.kill=kill,.log=log_event};
    if (level>=2 && !exiting()) {
        reset_cfg=rd(RESET,0); reset_io=rd(RESET,4); __atomic_store_n(&claimed,true,__ATOMIC_RELEASE);
        kill(NULL); sleep_ms(NULL,5);
        if (exiting()) goto done;
        wr(RESET,4,2); wr(RESET,0,1u<<9);
        if (exiting()) { kill(NULL); goto done; }
        sleep_ms(NULL,8);
    }
    device.may_write=level>=3;
    if (!zh_probe(&device)) goto done;
    if (level>=3) {
        uint64_t size=0; const char *name=zh_firmware_name(&device);
        const uint8_t *fw=name?hakios_wifi_file(name,&size):NULL;
        if (!zh_prepare(&device,fw,(size_t)size)) goto done;
        if (level==4) (void)zh_play_once(&device,1);
        if (level==5) serve();
    }
done:
    /* Level 1 never claims/reset-writes. All higher levels end reset-low. */
    kill(NULL);
    say("DONE stage/error",level,device.error);
    if (claimed) say("reset held LOW; original cfg/io (not restored)",reset_cfg,reset_io);
    thread_terminate(current_thread());
}
void hakios_ziyi_haptic_init(void)
{
    uint32_t ziyi=0; thread_t t;
    if (!PE_parse_boot_argn("ziyi",&ziyi,sizeof(ziyi)) || ziyi!=1 ||
        !PE_parse_boot_argn("ziyi_haptic",&level,sizeof(level)) || level<1 || level>5 ||
        level>ZIYI_HAPTIC_MAX_STAGE) return;
    say("BEGIN host-built UNVERIFIED stage",level,0);
    if (kernel_thread_start(worker,NULL,&t)==KERN_SUCCESS) thread_deallocate(t);
}
