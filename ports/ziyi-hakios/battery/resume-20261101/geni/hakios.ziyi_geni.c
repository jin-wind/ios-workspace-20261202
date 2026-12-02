/* SPDX-License-Identifier: GPL-2.0-only
 * Standalone opt-in diagnostic adapter, no automatic init/thread registration.
 * Main alone adds the call site, guarantees exclusive QUP1 SE4 ownership and
 * serializes clock-vote RMW with any other GCC clock manager. No phone runner.
 */
#include <kern/clock.h>
#include <libkern/libkern.h>
#include <libkern/OSAtomic.h>
#include <mach/mach_types.h>
#include <pexpert/pexpert.h>
#include <sys/systm.h>
#include <vm/memory_types.h>
#include "ziyi_geni.h"
#include "ziyi_geni_regs.h"
#include "../fuelgauge/ziyi_bq27z561.h"
extern vm_offset_t ml_io_map_unmappable(vm_offset_t,vm_size_t,unsigned int);
extern void ml_io_unmap(vm_offset_t,vm_size_t);
extern void loader_log_line(const char *);
void hakios_ziyi_geni_init(void);
/* Include the implementation for ONE drop-in object; do not also link core.o. */
#include "ziyi_geni.c"

struct zg_xnu { vm_offset_t map[ZG_SPACES]; };
static struct zg_xnu zg_native;
static struct zg_bus zg_controller;
static volatile UInt32 zg_once;
static uint32_t zg_xread(void *ctx,enum zg_space s,uint32_t off)
{
    struct zg_xnu *x=ctx;
    uint32_t v;
    __asm__ volatile("ldr %w0,[%1]" : "=r"(v) : "r"(x->map[s]+off) : "memory");
    __asm__ volatile("dmb oshld" ::: "memory");
    return v;
}
static void zg_xwrite(void *ctx,enum zg_space s,uint32_t off,uint32_t v)
{
    struct zg_xnu *x=ctx;
    __asm__ volatile("dmb oshst" ::: "memory");
    __asm__ volatile("str %w0,[%1]" :: "r"(v),"r"(x->map[s]+off) : "memory");
    __asm__ volatile("dsb sy" ::: "memory");
}
static uint64_t zg_xtime(void *ctx)
{
    uint64_t ns;
    (void)ctx;
    absolutetime_to_nanoseconds(mach_absolute_time(),&ns);
    return ns/1000;
}
static void zg_xdelay(void *ctx,uint32_t us) { (void)ctx; delay((int)us); }
static void zg_clock_live(const char *phase)
{
    uint32_t vote=zg_xread(&zg_native,ZG_VOTE,G_VOTE);
    uint32_t m=zg_xread(&zg_native,ZG_GCC,G_M_AHB), sl=zg_xread(&zg_native,ZG_GCC,G_S_AHB);
    uint32_t se=zg_xread(&zg_native,ZG_GCC,G_SE),cmd=zg_xread(&zg_native,ZG_GCC,G_CMD);
    uint32_t cfg=zg_xread(&zg_native,ZG_GCC,G_CFG),dfs=zg_xread(&zg_native,ZG_GCC,G_DFS),perf[8];
    char text[512];
    for(unsigned i=0;i<8;i++) perf[i]=zg_xread(&zg_native,ZG_GCC,G_PERF(i));
    snprintf(text,sizeof(text),"ziyi-geni: CLK_LIVE %s vote=%#x M@128004=%#x S@128008=%#x SE@1284dc=%#x CMD@1284e4=%#x CFG@1284e8=%#x DFS@1284f8=%#x active_level=%u wanted=%u hwcgM=%u/voteM=%u hwcgS=%u/voteS=%u\n",phase,vote,m,sl,se,cmd,cfg,dfs,(dfs>>1)&15,zg_controller.dfs_index,(m>>1)&1,(vote>>20)&1,(sl>>1)&1,(vote>>21)&1);
    loader_log_line(text);printf("%s",text);
    snprintf(text,sizeof(text),"ziyi-geni: DFS_LIVE slots0..7=%#x/%#x/%#x/%#x/%#x/%#x/%#x/%#x want_mask=%#x want_value=%#x\n",perf[0],perf[1],perf[2],perf[3],perf[4],perf[5],perf[6],perf[7],CFG_MASK,CFG_XO);
    loader_log_line(text);printf("%s",text);
}
static void zg_report(const char *phase,int result)
{
    zg_clock_live(phase); /* GCC only, never reads SE after close or clock loss */
    const struct zg_snapshot *s=&zg_controller.seen;
    char text[512];
    snprintf(text,sizeof(text),
        "ziyi-geni: %s rc=%d(%s) vote=%#x cbcr=%#x/%#x/%#x rcg=%#x cfg=%#x dfs=%#x se_read=%u fw=%#x/%#x hw=%#x/%#x ios=%#x status=%#x irq=%#x poison=%u cleanup=%d elapsed_us=%llu\n",
        phase,result,zg_error_string(result),s->vote,s->cbcr[0],s->cbcr[1],s->cbcr[2],
        s->rcg,s->cfg,s->dfs,s->se_read,s->fw,s->fw_s,s->hw_tx,s->hw_rx,s->ios,
        s->status,zg_controller.irq_seen,zg_controller.poison,zg_controller.cleanup_error,
        (unsigned long long)zg_controller.elapsed_us);
    loader_log_line(text); printf("%s",text);
    snprintf(text,sizeof(text),"ziyi-geni: gpio48=%#x/%#x gpio49=%#x/%#x last_ios=%#x last_status=%#x saved=%u pins=%u cfg_changed=%u retained_votes=%#x\n",
        s->gpio[0],s->gpio_io[0],s->gpio[1],s->gpio_io[1],zg_controller.last_ios,
        zg_controller.last_status,zg_controller.nsave,zg_controller.pins_saved,
        zg_controller.cfg_changed,zg_controller.added_votes);
    loader_log_line(text); printf("%s",text);
}
void hakios_ziyi_geni_init(void)
{
    uint32_t ziyi=0,stage=0;
    const uint32_t pa[ZG_SPACES]={ZG_GCC_PA,ZG_VOTE_PA,ZG_GPIO_PA,ZG_SE_PA};
    if (!PE_parse_boot_argn("ziyi",&ziyi,sizeof(ziyi))||ziyi!=1||
        !PE_parse_boot_argn("ziyi_fg_geni",&stage,sizeof(stage))||stage<1||stage>3)
        return;
    if (!OSCompareAndSwap(0,1,&zg_once)) return; /* no retry after poison */
    for (unsigned i=0;i<ZG_SPACES;i++) {
        zg_native.map[i]=ml_io_map_unmappable(pa[i],ZG_MAP_SIZE,VM_WIMG_IO);
        if (!zg_native.map[i]) {
            loader_log_line("ziyi-geni: MAP_FAILED (no register access)\n");
            goto unmap;
        }
    }
    struct zg_io io={&zg_native,zg_xread,zg_xwrite,zg_xtime,zg_xdelay};
    int result=zg_init(&zg_controller,&io);
    if (result) goto unmap;
    result=zg_survey(&zg_controller); zg_report("survey",result);
    if (stage==1) goto unmap;
    result=zg_open(&zg_controller); zg_report("qualification",result);
    if (!result && stage==3) {
        /* Actual existing client, all four reads, no synthesized values. */
        struct zfg_transport transport={&zg_controller,zg_transfer};
        struct zfg_sample sample;
        int status=zfg_poll(&transport,zg_xtime(NULL)/1000,&sample);
        char text[320];
        snprintf(text,sizeof(text),"ziyi-geni: BQ27Z561 client_rc=%d valid=%d transport_rc=%d failed_field=%u raw=%04x/%04x/%04x/%04x soc=%u mv=%u raw_ma=%d milliC=%d\n",
            status,sample.valid,sample.transport_error,(unsigned)sample.failed_field,
            sample.raw[0],sample.raw[1],sample.raw[2],sample.raw[3],sample.soc_percent,
            sample.voltage_mv,sample.current_raw_ma,sample.temperature_millic);
        loader_log_line(text); printf("%s",text);
        zg_report("transfer",zg_controller.last_error);
    }
    result=zg_close(&zg_controller); zg_report("close",result);
unmap:
    /* Unmapping virtual windows does not cut clocks or release stuck bus.
     * A poisoned session retains hardware state, and is never retried. */
    for (unsigned i=0;i<ZG_SPACES;i++) if (zg_native.map[i]) {
        ml_io_unmap(zg_native.map[i],ZG_MAP_SIZE); zg_native.map[i]=0;
    }
}
