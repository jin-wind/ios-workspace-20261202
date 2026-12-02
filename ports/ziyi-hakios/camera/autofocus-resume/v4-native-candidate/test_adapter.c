/* Actual adapter/extracted stream functions; fake bus/time/frames only. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <pthread.h>
#include <time.h>
#include <sys/errno.h>
#include "ziyi_capture_helpers.h"
#include "ziyi_camdev.h"
#include "hakios.camera.h"
#ifndef __unused
#define __unused __attribute__((unused))
#endif
#define LCK_GRP_DECLARE(a,b) int a __attribute__((unused))
#define LCK_MTX_DECLARE(a,b) pthread_mutex_t a=PTHREAD_MUTEX_INITIALIZER
#define NSEC_PER_MSEC 1000000ull
#define NSEC_PER_SEC 1000000000ull
#define PZERO 0
typedef uintptr_t vm_offset_t;
static struct { unsigned sda,scl; } sensor={72,73};
static bool cam_vaf_voted=true, cam_pmic_known=true, l5_saved=true;
static unsigned opt=1, fail_on;
static atomic_uint calls, motor_calls, in_transfer;
static atomic_ullong now_ns=1000000000ull;
static void lck_mtx_lock(pthread_mutex_t *l) { assert(!pthread_mutex_lock(l)); }
static void lck_mtx_unlock(pthread_mutex_t *l) { assert(!pthread_mutex_unlock(l)); }
static void wakeup(void *p) { (void)p; }
static int msleep(void *p,pthread_mutex_t *l,int pri,const char *name,struct timespec *ts)
{ (void)p;(void)l;(void)pri;(void)name;atomic_fetch_add(&now_ns,(uint64_t)ts->tv_sec*NSEC_PER_SEC+ts->tv_nsec);return 0; }
static uint64_t mach_absolute_time(void) { return atomic_fetch_add(&now_ns,1000); }
static void absolutetime_to_nanoseconds(uint64_t a,uint64_t *b) { *b=a; }
static void nanoseconds_to_absolutetime(uint64_t a,uint64_t *b) { *b=a; }
static void us(unsigned n) { atomic_fetch_add(&now_ns,(uint64_t)n*1000); }
static void say(const char *fmt,...) { (void)fmt; }
static bool PE_parse_boot_argn(const char *n,void *v,unsigned len)
{ assert(!strcmp(n,"ziyi_af") && len==sizeof(int));*(int *)v=(int)opt;return true; }
static bool transfer(void *bus,uint8_t a,const uint8_t *p,unsigned n,uint8_t *r,unsigned rn);
#include "extracted_adapter.inc"
static bool transfer(void *bus,uint8_t a,const uint8_t *p,unsigned n,uint8_t *r,unsigned rn)
{
    assert(bus==&sensor && !r && !rn && p && n>=2 && n<=4);
    assert(pthread_mutex_trylock(&zst_cci)==EBUSY); /* both clients serialize */
    assert(atomic_fetch_add(&in_transfer,1)==0);
    unsigned c=atomic_fetch_add(&calls,1)+1;
    if(a==0x0c) atomic_fetch_add(&motor_calls,1); else assert(a==0x10);
    us(100);
    assert(atomic_fetch_sub(&in_transfer,1)==1);
    return !fail_on || c!=fail_on;
}
/* All resets below create separate HOST fixtures, not production reset paths. */
static void host_reset(void) {
    zst_af=(struct zaf_state){0};zst_af_transactions=0;zst_af_park_rc=0;
    calls=motor_calls=0;fail_on=0;zst.fault=zst.unsafe=false;zst.exp_fail=0;
    zst.running=zst.alive=zst.stop_req=false;zst.gen++;
}
static void begin(void) {
    assert(!zst_af_preflight());assert(!zst_af_open());
    assert(zst_af.active && !zst_af.parked && zst_af.position==370 && !zst_af_after);
    zst.running=zst.alive=true;zst.stop_req=false;zst.mode.frame_lines_max=13544;
}
static void end(bool vio_ok) {
    zst.stop_req=true;zst.alive=false;zst_af_close();zst_af_finish_close(vio_ok);zst.running=false;
}
int main(void) {
    opt=0;assert(!zst_af_preflight() && !zst_af_open() && !motor_calls);
    opt=2;assert(!zst_af_preflight() && !zst_af_open() && !motor_calls);
    opt=1;l5_saved=false;assert(!zst_af_open() && !motor_calls);l5_saved=true;
    begin();assert(!zst_set_focus(386));
    assert(zst_write_exposure(100,1024,6772,true)); /* same CCI lock, no changes to sequence */
    struct ziyi_camdev_frame fr={0};
    zst.st[0]=ZB_READY;zst.seq[0]=1;zst.time[0]=zst_af_after-1;
    zst.st[1]=ZB_HELD;zst.seq[1]=2;zst.time[1]=zst_af_after-1;
    zst.st[2]=ZB_READY;zst.seq[2]=3;zst.time[2]=zst_af_after;
    assert(!zst_get_frame(0,1,&fr) && fr.sequence==3 && zst.st[0]==ZB_FREE && zst.st[1]==ZB_HELD);
    zst_put_frame(&fr);assert(zst.st[2]==ZB_FREE && zst.st[1]==ZB_HELD);
    assert(!zst_set_focus(370));end(true);
    assert(zst_af.parked && !zst_af.faulted && zst_af.moves==2 && motor_calls==10);
    begin();assert(zst_af.moves==2 && zst_af.sessions==2);
    assert(!zst_set_focus(386) && !zst_set_focus(370));end(true);
    assert(zst_af.parked && zst_af.moves==4 && motor_calls==20 && zst_af_transactions==20);
    unsigned count=calls;assert(zst_af_preflight()==ENOSPC && calls==count);
    host_reset();begin();end(false); /* VIO restoration failure revokes a park receipt */
    count=calls;assert(zst_af.faulted && !zst_af.parked && zst_af_preflight()==EIO && calls==count);
    host_reset();begin();zst.fault=true;count=calls;end(true);
    assert(calls==count && zst_af.faulted && zst_af_preflight()==EIO);
    host_reset();begin();fail_on=calls+1;assert(zst_set_focus(386)==EIO);count=calls;
    end(true);assert(zst_af_preflight()==EIO && calls==count);
    puts("HOST PASS actual adapter: opt-in, clean reopen, lease/CCI/epoch retained, boot budget, VIO/stream/NACK refusal before power-up. Native v4 UNTESTED.");
}
