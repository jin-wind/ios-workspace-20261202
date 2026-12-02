/* Compiles extracted, ACTUAL candidate functions. MMIO/time/locks are inert
 * host fixtures. This proves control/lease contracts, not hardware timing. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <sys/errno.h>
#include <sys/types.h>
#include <time.h>
#include "ziyi_capture_helpers.h"
#include "ziyi_camdev.h"
#include "hakios.camera.h"

#ifndef __unused
#define __unused __attribute__((unused))
#endif
#define LCK_GRP_DECLARE(a,b) int a __attribute__((unused))
#define LCK_MTX_DECLARE(a,b) int a __attribute__((unused))
#define NSEC_PER_MSEC 1000000ull
#define NSEC_PER_SEC 1000000000ull
#define PZERO 0
#define VFE(x) (0x10000u+(x))
#define CSID(x) (0x20000u+(x))
#define CB(x) (0x30000u+(x))
typedef uintptr_t vm_offset_t;
static struct { unsigned cbn; } zs;
static uint64_t now_ns, done_at, halt_at;
static uint32_t wm, ctrl, done_bus, hw_addr, fsr, top0, top2, rxerr, rdierr;
static bool no_done, fail_immediate, fail_boundary, post_halt_error, post_halt_smmu;
static unsigned immediate_writes, boundary_writes, tests, trace_n;
static struct { uint32_t addr, value; } trace[256];
static uint64_t mach_absolute_time(void) { return now_ns+=1000; }
static void absolutetime_to_nanoseconds(uint64_t a,uint64_t *b) { *b=a; }
static void nanoseconds_to_absolutetime(uint64_t a,uint64_t *b) { *b=a; }
static void us(unsigned n) { now_ns+=(uint64_t)n*1000; }
static void say(const char *fmt,...) { (void)fmt; }
static void lck_mtx_lock(int *l) { (void)l; }
static void lck_mtx_unlock(int *l) { (void)l; }
static void wakeup(void *p) { (void)p; }
static int msleep(void *p,int *l,int pri,const char *name,struct timespec *ts)
{ (void)p;(void)l;(void)pri;(void)name;now_ns+=(uint64_t)ts->tv_sec*NSEC_PER_SEC+ts->tv_nsec;return 0; }
static uint64_t zf_after_us(uint64_t t) { return now_ns+t*1000; }
static void wr(uint32_t addr,uint32_t value)
{
    assert(trace_n<256); trace[trace_n].addr=addr;trace[trace_n++].value=value;
    if(addr==VFE(ZC_WM0_CFG)) wm=value;
    if(addr==CSID(ZC_CSID_RDI0_CTRL_ADDR)) {
        ctrl=value;
        if((value&3)==2) { assert(wm==0); immediate_writes++; halt_at=now_ns+100000; }
        if((value&3)==0) { boundary_writes++; halt_at=now_ns+27000000; }
    }
}
static uint32_t rd(uint32_t addr)
{
    if(addr==VFE(0x1a28)) return !no_done && now_ns>=done_at?done_bus:0;
    if(addr==VFE(0x44)) return 0; /* Native frame-v4/v5: VFE SOF/EOF remain zero. */
    if(addr==VFE(0x40)) return top0;
    if(addr==VFE(0x48)) return top2;
    if(addr==VFE(ZC_WM0_ADDR_STATUS_0)) return hw_addr;
    if(addr==CSID(0x20)) return rxerr;
    if(addr==CSID(0x30)) return rdierr|((post_halt_error && immediate_writes)?4:0);
    if(addr==CSID(ZC_CSID_RDI0_CTRL_ADDR)) return ctrl;
    if(addr==CSID(ZC_CSID_RDI0_STATUS_ADDR)) {
        return now_ns>=halt_at && (((ctrl&3)==2 && !fail_immediate) || ((ctrl&3)==0 && !fail_boundary));
    }
    return 0;
}
static uint32_t zr(uint32_t addr) { assert(addr==CB(0x58)||addr==CB(0x60)||addr==CB(0x64)||addr==CB(0x68));return addr==CB(0x58)?fsr|((post_halt_smmu && immediate_writes)?2:0):0; }
static int zf_emit(void *p,enum zc_block block,uint32_t addr,uint32_t value,uint32_t delay)
{ (void)p;assert(block==ZC_VFE);wr(VFE(addr),value);us(delay);return 0; }

#include "extracted_stream.inc"

static void reset(unsigned mode)
{
    memset(&zst,0,sizeof(zst));memset(&zst_perf,0,sizeof(zst_perf));
    now_ns=1000000000;done_at=now_ns+31000000;halt_at=UINT64_MAX;
    wm=0;ctrl=1;done_bus=ZC_BUS_WM0_DONE|1;hw_addr=0x10000000;
    fsr=0x400;top0=0x10;top2=rxerr=rdierr=0;
    no_done=fail_immediate=fail_boundary=post_halt_error=post_halt_smmu=false;immediate_writes=boundary_writes=trace_n=0;
    zst_perf.mode=mode;zst.e_fll=6772;
    assert(zc_raw10_layout_make(&zst.L[0],2048,1536,0x10000000,4u<<20,1,3,0x210,0)==0);
    zst.mode.frame_lines_min=6772;zst.mode.frame_lines_max=13544;
    zst.running=true;zst.gen=7;
}
static bool capture(void)
{ uint64_t t=0;bool ok=zst_capture(0,&t);assert(t && wm==0);tests++;return ok; }
static void test_halt(void)
{
    reset(0);assert(capture());assert(!immediate_writes && boundary_writes==1);
    unsigned count=trace_n;unsigned char original[sizeof(trace)];memcpy(original,trace,sizeof(trace));
    reset(1);assert(capture());assert(trace_n==count && !memcmp(trace,original,count*sizeof(trace[0])));
    assert(zst_perf.attempts==1);
    reset(2);assert(capture());assert(immediate_writes==1 && !boundary_writes && zst_perf.fast_uses==1);
    /* Existing CTRL upper bits are preserved, as stock stop_rdi_path specifies. */
    ctrl=0xa5a50001;trace_n=0;assert(zst_perf_halt());assert(ctrl==0xa5a50002);tests++;
    reset(2);fail_immediate=true;assert(!capture());
    assert(immediate_writes==1 && boundary_writes==1 && zst_perf.mode==1 && zst.errors==1);
    reset(2);fail_immediate=fail_boundary=true;assert(!capture());assert(zst_perf.mode==1);
    reset(2);no_done=true;assert(!capture());assert(!immediate_writes && boundary_writes==1 && now_ns<1800000000);
    reset(2);hw_addr+=4;assert(!capture());assert(!immediate_writes && zst_perf.mode==2);
    reset(2);fsr|=2;assert(!capture());assert(zst.fault && !immediate_writes);
    reset(2);done_bus|=ZC_BUS_ERROR_MASK;assert(!capture());assert(!immediate_writes);
    reset(2);top0|=ZC_VFE_RDI0_ERROR_IRQ_MASK0;assert(!capture());assert(!immediate_writes);
    reset(2);top2|=ZC_VFE_RDI0_ERROR_IRQ_MASK2;assert(!capture());assert(!immediate_writes);
    reset(2);rxerr=ZC_CSID_RX_FATAL_ERR_MASK;assert(!capture());assert(!immediate_writes);
    reset(2);rdierr=ZC_CSID_RDI0_NON_FATAL_ERR_MASK;assert(!capture());assert(!immediate_writes);
    reset(2);assert(capture());rdierr=4;trace_n=0;assert(!capture());assert(zst_perf.mode==1);
    reset(2);post_halt_error=true;assert(!capture());assert(zst_perf.mode==1 && zst.errors==1);
    reset(2);post_halt_smmu=true;assert(!capture());assert(zst_perf.mode==1 && zst.fault);
    reset(1);fail_boundary=true;assert(!capture());assert(!immediate_writes);
    /* A stale/invalid mode never authorizes immediate halt. */
    reset(99);assert(capture());assert(!immediate_writes);
}
static void test_lease(void)
{
    reset(0);struct ziyi_camdev_frame f={0};
    zst.st[0]=ZB_READY;zst.seq[0]=1;zst.st[1]=ZB_READY;zst.seq[1]=2;
    zst.va[1]=0x1000;zst.time[1]=1234;zst.lines[1]=100;zst.gain[1]=1024;zst.fll[1]=6772;
    assert(zst_get_frame(0,10,&f)==0 && f.sequence==2 && f.time==1234 && f.dma);
    assert(zst.st[1]==ZB_HELD && zst.st[0]==ZB_READY);tests++;
    zst_put_frame(&f);assert(zst.st[1]==ZB_FREE);zst_put_frame(&f);assert(zst.st[1]==ZB_FREE);tests++;
    zst.st[1]=ZB_HELD;zst.gen++;zst_put_frame(&f);assert(zst.st[1]==ZB_HELD);tests++;
    f.cookie=0;zst_put_frame(&f);f.cookie=(void *)4;zst_put_frame(&f);assert(zst.st[1]==ZB_HELD);tests++;
    assert(zst_get_frame(2,10,&f)==EAGAIN);assert(zst.st[1]==ZB_HELD);tests++;
    zst.stop_req=true;assert(zst_get_frame(0,10,&f)==EAGAIN);tests++;
    zst.fault=true;assert(zst_get_frame(0,10,&f)==EIO);tests++;
}
static void test_exposure(void)
{
    reset(0);
    uint32_t state=123;
    for(unsigned i=0;i<10000;i++) {
        state=state*1664525u+1013904223u;
        uint32_t lines=state&0xffff, gain=state>>16, fll=i%3?state&0xffff:0;
        uint32_t l=lines<4?4:lines>13496?13496:lines;
        uint32_t g=gain<1024?1024:gain>16384?16384:gain;
        uint32_t fl=fll?fll:(l+48>6772?l+48:6772);
        fl=fl<6772?6772:fl>13544?13544:fl;l=l>fl-48?fl-48:l;
        assert(zst_set_exposure(lines,gain,fll)==0 && zst.ask_pending);
        assert(zst.ask_lines==l && zst.ask_gain==g && zst.ask_fll==fl);tests++;
    }
}
int main(void)
{
    test_halt();test_lease();test_exposure();
    printf("PASS %u stream contracts (actual extracted functions, inert MMIO; NOT native)\n",tests);
    return 0;
}
