/* Real BQ producer: 5s polls, one bounded open/read4/close per session.
 * No bus reset, charger action or synthetic values; no constructor/auto-start.
 * Calls the SAME zg_* backend linked for the qualified one-shot GENI probe,
 * not another copied hardware implementation. Four16KiB VA maps exist only for worker lifetime. Normal stop revokes lease,
 * wakes/joins worker, and lets THAT worker unmap after its final callback.
 */
#include <kern/clock.h>
#include <kern/locks.h>
#include <kern/thread.h>
#include <kern/sched_prim.h>
#include <libkern/libkern.h>
#include <os/atomic_private.h>
#include <mach/mach_types.h>
#include <pexpert/pexpert.h>
#include <sys/errno.h>
#include <sys/systm.h>
#include <vm/memory_types.h>
#include "hakios.ziyi_battery_poll.h"
#include "ziyi_battery_poll.h"
#include "../native_probe.h" /* standalone diagnostic observation only */
#include "geni_api/ziyi_geni.h"
#include "geni_api/ziyi_geni_regs.h"
#include "ziyi_battery_poll.c"
extern vm_offset_t ml_io_map_unmappable(vm_offset_t,vm_size_t,unsigned int);
extern void ml_io_unmap(vm_offset_t,vm_size_t);
extern void loader_log_line(const char *);
extern kern_return_t thread_terminate(thread_t);

static LCK_GRP_DECLARE(zbp_group,"ziyi-realbattery");
static LCK_MTX_DECLARE(zbp_state_lock,&zbp_group);
static LCK_MTX_DECLARE(zbp_qup_lock,&zbp_group);
static uint32_t zbp_qup_bad;
static uint32_t zbp_stop_requested,zbp_quiesced;
static uint64_t zbp_published_lease;
static bool zbp_configured,zbp_running;
static unsigned zbp_stoppers;
static thread_t zbp_runner;
static int zbp_sleep_event,zbp_exit_event;
static struct zbp_session poller;
static struct {
    vm_offset_t maps[ZG_SPACES];
    struct zg_bus bus;
    struct zfg_client gauge;
} hardware;

int zbp_qup_claim(void)
{
    lck_mtx_lock(&zbp_qup_lock);
    if(os_atomic_load(&zbp_qup_bad,acquire)){lck_mtx_unlock(&zbp_qup_lock);return EIO;}
    return 0;
}
void zbp_qup_poison(void) { os_atomic_store(&zbp_qup_bad,1u,release); } /* caller owns lock */
void zbp_qup_release(void) { lck_mtx_unlock(&zbp_qup_lock); }
static uint32_t zbp_read(void *ctx,enum zg_space s,uint32_t off)
{
    (void)ctx;uint32_t value;
    __asm__ volatile("ldr %w0,[%1]":"=r"(value):"r"(hardware.maps[s]+off):"memory");
    __asm__ volatile("dmb oshld":::"memory");return value;
}
static void zbp_write(void *ctx,enum zg_space s,uint32_t off,uint32_t value)
{
    (void)ctx;__asm__ volatile("dmb oshst":::"memory");
    __asm__ volatile("str %w0,[%1]"::"r"(value),"r"(hardware.maps[s]+off):"memory");
    __asm__ volatile("dsb sy":::"memory");
}
static uint64_t zbp_now_us(void *ctx)
{(void)ctx;uint64_t ns;absolutetime_to_nanoseconds(mach_absolute_time(),&ns);return ns/1000;}
static void zbp_delay(void *ctx,uint32_t us) {(void)ctx;delay((int)us);}
static int zbp_stopping(void *ctx)
{(void)ctx;return os_atomic_load(&zbp_stop_requested,acquire)!=0||os_atomic_load(&zbp_quiesced,acquire)!=0;}
static void zbp_unmap(void *ctx)
{
    (void)ctx;
    for(unsigned i=0;i<ZG_SPACES;i++)if(hardware.maps[i]){
        ml_io_unmap(hardware.maps[i],ZG_MAP_SIZE);hardware.maps[i]=0;
    }
}
static int zbp_map(void *ctx)
{
    const uint32_t pa[ZG_SPACES]={ZG_GCC_PA,ZG_VOTE_PA,ZG_GPIO_PA,ZG_SE_PA};
    for(unsigned i=0;i<ZG_SPACES;i++){
        hardware.maps[i]=ml_io_map_unmappable(pa[i],ZG_MAP_SIZE,VM_WIMG_IO);
        if(!hardware.maps[i]){zbp_unmap(ctx);return ENOMEM;}
    }
    struct zg_io io={NULL,zbp_read,zbp_write,zbp_now_us,zbp_delay};
    int e=zg_init(&hardware.bus,&io);
    if(e){zbp_unmap(ctx);return e;}
    hardware.gauge.transport=(struct zfg_transport){&hardware.bus,zg_transfer};
    return 0;
}
static int zbp_claim(void *ctx) {(void)ctx;return zbp_qup_claim();}
static void zbp_release(void *ctx) {(void)ctx;zbp_qup_release();}
static void zbp_bad(void *ctx) {(void)ctx;zbp_qup_poison();}
static int zbp_open(void *ctx) {(void)ctx;return zg_open(&hardware.bus);}
static int zbp_measure(void *ctx,struct zfg_sample *sample)
{(void)ctx;return zfg_client_poll(&hardware.gauge,hakios_battery_now_ms(),sample);}
static int zbp_close(void *ctx) {(void)ctx;return zg_close(&hardware.bus);}
static int zbp_poisoned(void *ctx) {(void)ctx;return hardware.bus.poison!=0;}
static void zbp_summary(int result)
{
    char text[320];
    snprintf(text,sizeof(text),"ziyi-battery: poll rc=%d attempts=%llu samples=%llu failures=%llu open=%d read=%d close=%d publish=%d poison=%u; no unknown fields published\n",
        result,poller.attempts,poller.samples,poller.failures,poller.last_open,poller.last_read,poller.last_close,poller.last_publish,hardware.bus.poison);
    loader_log_line(text);printf("%s",text);
}
static void zbp_done(void)
{
    zbp_finish(&poller);
    os_atomic_store(&zbp_published_lease,0ull,release);
    lck_mtx_lock(&zbp_state_lock);
    zbp_running=false;zbp_runner=NULL;
    thread_wakeup(&zbp_exit_event);
    lck_mtx_unlock(&zbp_state_lock);
}
static void zbp_thread(void *arg,wait_result_t result)
{
    (void)arg;(void)result;
    lck_mtx_lock(&zbp_state_lock);zbp_runner=current_thread();lck_mtx_unlock(&zbp_state_lock);
    while(!zbp_stopping(NULL)){
        int rc=zbp_tick(&poller,hakios_battery_now_ms());
        if(rc!=ZBP_IDLE && (poller.attempts<=3 || rc<0 || !(poller.attempts%12)))zbp_summary(rc);
        if(rc==ZBP_STOP || poller.terminal)break;
        uint64_t now=hakios_battery_now_ms(),deadline;
        uint32_t ms=poller.next_ms>now?(uint32_t)(poller.next_ms-now):1;
        if(ms>1000)ms=1000; /* expire provider at least once/second; hardware stays5s */
        clock_interval_to_deadline(ms,NSEC_PER_MSEC,&deadline);
        lck_mtx_lock(&zbp_state_lock);
        bool wait=!zbp_stopping(NULL);
        if(wait)(void)assert_wait_deadline(&zbp_sleep_event,THREAD_UNINT,deadline);
        lck_mtx_unlock(&zbp_state_lock);
        if(wait)thread_block(THREAD_CONTINUE_NULL);
    }
    zbp_done();
    (void)thread_terminate(current_thread());
}
static int zbp_resume_impl(bool explicit_wake);
void hakios_ziyi_battery_monitor_init(void)
{
    uint32_t ziyi=0,enabled=0,diagnostic=0;
    if(!PE_parse_boot_argn("ziyi",&ziyi,sizeof(ziyi))||ziyi!=1||
       !PE_parse_boot_argn("ziyi_realbattery",&enabled,sizeof(enabled))||enabled!=1)return;
    PE_parse_boot_argn("ziyi_fg_geni",&diagnostic,sizeof(diagnostic));
    if(diagnostic){loader_log_line("ziyi-battery: refuse production poll with one-shot BQ diagnostic\n");return;}
    lck_mtx_lock(&zbp_state_lock);
    if(zbp_configured||zbp_stopping(NULL)){lck_mtx_unlock(&zbp_state_lock);return;}
    zbp_configured=true;lck_mtx_unlock(&zbp_state_lock);
    int rc=zbp_resume_impl(false); /* late boot init must never undo a stop */
    if(rc){char text[96];snprintf(text,sizeof(text),"ziyi-battery: start refused rc=%d\n",rc);loader_log_line(text);}
}
int hakios_ziyi_battery_monitor_resume(void)
{ return zbp_resume_impl(true); }
static int zbp_resume_impl(bool explicit_wake)
{
    lck_mtx_lock(&zbp_state_lock);
    if(!zbp_configured){lck_mtx_unlock(&zbp_state_lock);return EPERM;}
    if(zbp_running||zbp_stoppers){lck_mtx_unlock(&zbp_state_lock);return EBUSY;}
    if(!explicit_wake&&zbp_stopping(NULL)){lck_mtx_unlock(&zbp_state_lock);return ECANCELED;}
    if(os_atomic_load(&zbp_quiesced,acquire)||os_atomic_load(&zbp_qup_bad,acquire)||hardware.bus.poison){
        lck_mtx_unlock(&zbp_state_lock);return EIO;
    }
    os_atomic_store(&zbp_stop_requested,0u,release);
    zbp_running=true;
    lck_mtx_unlock(&zbp_state_lock);
    struct zbp_ops ops={NULL,zbp_stopping,zbp_map,zbp_unmap,zbp_claim,zbp_release,
        zbp_open,zbp_measure,zbp_close,zbp_poisoned,zbp_bad};
    int start_rc=zbp_start(&poller,&ops,hakios_battery_now_ms());
    if(start_rc){zbp_done();return EIO;}
    os_atomic_store(&zbp_published_lease,poller.token,release);
    if(zbp_stopping(NULL)){zbp_done();return ECANCELED;}
    thread_t thread;
    if(kernel_thread_start(zbp_thread,NULL,&thread)!=KERN_SUCCESS){zbp_done();return ENOMEM;}
    thread_deallocate(thread);
    loader_log_line("ziyi-battery: real-gauge producer scheduled; NO native success implied by thread start\n");
    return 0;
}
int hakios_ziyi_battery_monitor_stop(void)
{
    lck_mtx_lock(&zbp_state_lock);
    zbp_stoppers++;
    os_atomic_store(&zbp_stop_requested,1u,release);
    thread_wakeup(&zbp_sleep_event);
    bool self=zbp_runner==current_thread();
    lck_mtx_unlock(&zbp_state_lock);
    uint64_t token=os_atomic_load(&zbp_published_lease,acquire);
    if(token)(void)hakios_battery_unsubscribe(token); /* revoke before join */
    uint64_t deadline;clock_interval_to_deadline(3,NSEC_PER_SEC,&deadline);
    lck_mtx_lock(&zbp_state_lock);
    if(self){
        zbp_stoppers--;
        lck_mtx_unlock(&zbp_state_lock);return EDEADLK; /* no self-join */
    }
    while(zbp_running){
        if(mach_absolute_time()>=deadline){zbp_stoppers--;lck_mtx_unlock(&zbp_state_lock);return ETIMEDOUT;}
        (void)assert_wait_deadline(&zbp_exit_event,THREAD_UNINT,deadline);
        lck_mtx_unlock(&zbp_state_lock);thread_block(THREAD_CONTINUE_NULL);lck_mtx_lock(&zbp_state_lock);
    }
    int rc=(hardware.bus.poison||os_atomic_load(&zbp_qup_bad,acquire))?EIO:0;
    zbp_stoppers--;
    lck_mtx_unlock(&zbp_state_lock);
    return rc;
}
void hakios_ziyi_battery_monitor_quiesce(void)
{
    /* Panic/IRQ-disabled path: memory only. No provider lock/IOKit/MMIO/log. */
    os_atomic_store(&zbp_quiesced,1u,release);
    os_atomic_store(&zbp_stop_requested,1u,release);
}

/* No live bus snapshot/data race: worker writes are observed only after its
 * finish/unmap and state-lock running=false publication. No MMIO here. */
int zbl_monitor_snapshot(struct zbl_monitor *out)
{
    if(!out)return EINVAL;
    *out=(struct zbl_monitor){0};
    lck_mtx_lock(&zbp_state_lock);
    out->running=zbp_running;out->configured=zbp_configured;out->stoppers=zbp_stoppers;
    if(!zbp_running && !zbp_stoppers) {
        out->details_valid=1;
        for(unsigned i=0;i<ZG_SPACES;i++)if(hardware.maps[i])out->mapped++;
        out->ready=hardware.bus.ready;out->poison=hardware.bus.poison;
        out->shared_poison=os_atomic_load(&zbp_qup_bad,acquire);
        out->nsave=hardware.bus.nsave;out->pins=hardware.bus.pins_saved;
        out->cfg_changed=hardware.bus.cfg_changed;out->added_votes=hardware.bus.added_votes;
        out->terminal=poller.terminal;out->last_open=poller.last_open;
        out->last_read=poller.last_read;out->last_close=poller.last_close;
        out->last_publish=poller.last_publish;
        out->attempts=poller.attempts;out->samples=poller.samples;out->failures=poller.failures;
    }
    lck_mtx_unlock(&zbp_state_lock);
    return 0;
}
