/* HOST model of the actual single-DMA routine. No physical I/O or native-looking log. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "macro_dma_layout.h"
typedef uintptr_t vm_offset_t;typedef uint64_t addr64_t;
#define TRUE 1
#define PAGE_SIZE 16384u
#define round_page(x) (((x)+PAGE_SIZE-1)&~(PAGE_SIZE-1))
#define ZF_BYTES (4u<<20)
#define ZF_IOVA 0x10000000u
#define ZF_FILL 0xa5a5a5a5u
#define VFE(r) (0x10000000u+(r))
#define CSID(r) (0x20000000u+(r))
#define CB(r) (0x30000000u+(r))
#define G(r) (0x40000000u+(r))
#define ZST_DONE_US 500000u
#define ZST_POLL_US 250u
struct ziyi_camera_frame {vm_offset_t va;uint64_t pa;uint32_t iova,width,height,stride,bytes,done_addr;bool valid;} ziyi_camera_frame;
struct zf_wait {uint32_t bus0,polls,sof,eof;bool done,ended;};
static struct {vm_offset_t tables,tbu;uint64_t tables_pa;unsigned smr;
    uint32_t smr_old,s2cr_old,hf_old,sf_old,tbu_old;bool smr_set,cb_set,axi_set,tbu_set;} zs;
static struct {bool poison;} zmn_hw;
static bool zf_skip_addr,armed,quiet,mapped,source_quiet,source_started;
static unsigned off_calls,on_calls,wait_calls,halt_calls;
static unsigned scenario,alloc_calls,addresses,arm_calls,bus_off,teardowns,cache_calls;
static void *allocations[2];
enum {OK,BUFFER_FAIL,TABLE_FAIL,SMMU_FAIL,SETUP_FAIL,EMIT_FAIL,TIMEOUT,WRONG_ADDR,
      FSR_FAULT,FSR_SS,BUS_ERROR,TOP0_ERROR,TOP2_ERROR,RX_ERROR,RDI_ERROR,HALT_FAIL,
      QUIET_FAIL,TAIL_DAMAGE,FSR_STATUS400,RETIRE_FAIL,BUS_RESTORE_FAIL,EMPTY,BOTTOM_MISSING,
      PRE_OFF_FAIL,ON_FAIL,FINAL_OFF_FAIL,RX_BIT24,POSTHALT_BIT24,NCASES};
static void say(const char *fmt,...){(void)fmt;}
static bool zf_alloc(vm_offset_t *va,uint64_t *pa,uint32_t bytes,uint32_t align)
{
    assert(alloc_calls<2);++alloc_calls;
    if((scenario==BUFFER_FAIL&&alloc_calls==1)||(scenario==TABLE_FAIL&&alloc_calls==2))return false;
    assert((alloc_calls==1&&bytes==ZF_BYTES&&align==(2u<<20))||(alloc_calls==2&&bytes==PAGE_SIZE&&align==PAGE_SIZE));
    allocations[alloc_calls-1]=calloc(1,bytes);assert(allocations[alloc_calls-1]);
    *va=(uintptr_t)allocations[alloc_calls-1];*pa=0x840000000ULL+alloc_calls*ZF_BYTES;return true;
}
static void zf_tables_fill(const uint64_t *pa,unsigned n){assert(pa&&n==1&&zs.tables&&!armed);}
static void flush_dcache64(addr64_t pa,unsigned bytes,int physical)
{assert(pa&&bytes==ZF_BYTES&&physical);++cache_calls;if(cache_calls>1)assert(quiet&&!mapped&&!armed);}
static void zf_bus_on(void){assert(source_quiet);zs.axi_set=zs.tbu_set=true;zs.tbu=0x50000000;}
static bool zf_smmu_up(void){mapped=zs.cb_set=zs.smr_set=true;zs.smr=124;return scenario!=SMMU_FAIL;}
static void zf_bus_off(void){assert(!mapped&&(quiet||!zs.axi_set));++bus_off;zs.axi_set=zs.tbu_set=false;}
static uint32_t rd(uint64_t a)
{
    if(a==VFE(ZC_WM0_ADDR_STATUS_0))return ZF_IOVA+(scenario==WRONG_ADDR?16:0);
    if(a==VFE(0x40))return scenario==TOP0_ERROR?ZC_VFE_RDI0_ERROR_IRQ_MASK0:0;
    if(a==VFE(0x48))return scenario==TOP2_ERROR?ZC_VFE_RDI0_ERROR_IRQ_MASK2:0;
    if(a==CSID(0x20))return scenario==RX_ERROR?ZC_CSID_RX_FATAL_ERR_MASK:
        scenario==RX_BIT24||((scenario==POSTHALT_BIT24)&&!armed&&halt_calls)?1u<<24:0;
    if(a==CSID(0x160))return 1200;
    if(a==CSID(0x130))return 0x2b07d0;
    if(a==CSID(0x108))return 0x2b1;
    if(a==CSID(0x30))return scenario==RDI_ERROR?ZC_CSID_RDI0_FATAL_ERR_MASK:0;
    if(a==0x00136010)return scenario==BUS_RESTORE_FAIL?1:0;
    return 0;
}
static uint32_t zr(uintptr_t a)
{
    if(a==CB(0x58))return scenario==FSR_FAULT?2:scenario==FSR_SS?1u<<30:scenario==FSR_STATUS400?0x400:0;
    if(a==G(0x800+4*zs.smr))return scenario==RETIRE_FAIL?1:zs.smr_old;
    if(a==G(0xc00+4*zs.smr))return zs.s2cr_old;
    if(a==CB(0)||a==zs.tbu+0x50)return 0;
    assert(!"unexpected register");return 0;
}
static void wr(uint64_t a,uint32_t v){assert(a==VFE(ZC_WM0_CFG)&&v==0);armed=false;}
static int zf_emit(void *p,enum zc_block b,uint32_t o,uint32_t v,uint32_t delay)
{
    (void)p;(void)v;assert(b==ZC_VFE&&!delay);
    if(!zf_skip_addr&&scenario==EMIT_FAIL)return -1;
    if(!zf_skip_addr&&o==ZC_WM0_IMAGE_ADDR)++addresses;
    return 0;
}
static bool zf_pipeline_setup(const struct zc_raw10_layout *L,const char **stage)
{
    (void)stage;assert(source_quiet&&!source_started&&zf_skip_addr);const struct zc_hfr hfr={0,1,0,1};
    assert(!zc_vfe570_wm0_emit(zf_emit,NULL,L,&hfr));return scenario!=SETUP_FAIL;
}
static void zf_vfe_clear(void){}
static void zf_csid_clear(void){}
static void zf_arm(const struct zc_raw10_layout *L)
{assert(source_quiet&&!source_started);assert(L->wm_cfg==0x10001&&L->wm_size==0xffff&&L->stride==2000&&addresses==1&&!armed);++arm_calls;armed=true;}
static void zf_wait_done(uint64_t timeout,unsigned poll,struct zf_wait *w)
{
    assert(armed&&source_started&&!source_quiet&&timeout==500000&&poll==250);++wait_calls;memset(w,0,sizeof(*w));
    if(scenario==TIMEOUT)return;
    w->done=w->ended=true;w->bus0=ZC_BUS_WM0_DONE;
    if(scenario==BUS_ERROR)w->bus0|=ZC_BUS_ERROR_MASK;
    armed=false;
    uint8_t *p=(uint8_t *)ziyi_camera_frame.va;
    if(scenario!=EMPTY)memset(p,0x35,scenario==BOTTOM_MISSING?ZMD_BYTES/2:ZMD_BYTES);
    if(scenario==TAIL_DAMAGE)p[ZMD_BYTES]=0;
}
static bool zf_rdi_halt(unsigned poll,unsigned count)
{assert(poll==100&&count==2000&&!armed);++halt_calls;return scenario!=HALT_FAIL;}
static bool zf_teardown(void)
{
    assert(!armed&&source_quiet);++teardowns;quiet=scenario!=QUIET_FAIL;
    if(quiet){mapped=scenario==RETIRE_FAIL;zs.cb_set=zs.smr_set=false;}
    return quiet;
}
#include "macro_dma_probe.inc"
static bool zmd_source_off(void)
{
    if(zmd_source_quiet)return true;
    ++off_calls;
    if(scenario==PRE_OFF_FAIL||(scenario==FINAL_OFF_FAIL&&on_calls))return false;
    assert(!armed);source_quiet=zmd_source_quiet=true;source_started=false;return true;
}
static bool zmd_source_on(void)
{
    assert(armed&&source_quiet&&zmd_source_quiet&&addresses==1&&on_calls==0);
    ++on_calls;source_quiet=zmd_source_quiet=false;
    if(scenario==ON_FAIL)return false;
    source_started=true;return true;
}
int main(void)
{
    for(scenario=0;scenario<NCASES;++scenario) {
        memset(&ziyi_camera_frame,0,sizeof(ziyi_camera_frame));memset(&zs,0,sizeof(zs));zmn_hw.poison=false;
        memset(allocations,0,sizeof(allocations));armed=quiet=mapped=zf_skip_addr=false;
        alloc_calls=addresses=arm_calls=bus_off=teardowns=cache_calls=0;
        source_quiet=source_started=zmd_source_quiet=false;off_calls=on_calls=wait_calls=halt_calls=0;
        bool ok=zmd_capture_one(),expected=scenario==OK||scenario==FSR_STATUS400;
        assert(ok==expected&&ziyi_camera_frame.valid==expected&&zmd_clean==expected);
        assert(teardowns==(unsigned)(scenario!=PRE_OFF_FAIL&&scenario!=FINAL_OFF_FAIL)&&addresses<=1&&arm_calls<=1&&!zf_skip_addr&&!armed);
        assert(on_calls<=1);if(scenario==ON_FAIL)assert(wait_calls==0);
        if(scenario==PRE_OFF_FAIL)assert(!addresses&&!arm_calls&&!on_calls&&!wait_calls);
        if(scenario==PRE_OFF_FAIL)assert(zmn_hw.poison&&!mapped&&cache_calls==0);
        else if(scenario==FINAL_OFF_FAIL)assert(zmn_hw.poison&&mapped&&!bus_off&&cache_calls==1);
        else if(scenario==QUIET_FAIL||scenario==RETIRE_FAIL)assert(zmn_hw.poison&&mapped&&!bus_off&&cache_calls==1);
        else if(scenario==BUS_RESTORE_FAIL)assert(zmn_hw.poison&&!mapped&&bus_off==1&&cache_calls==1);
        else assert(!zmn_hw.poison&&!mapped&&bus_off==1);
        if(ok)assert(ziyi_camera_frame.bytes==2400000&&ziyi_camera_frame.stride==2000&&
            ziyi_camera_frame.width==1600&&ziyi_camera_frame.height==1200&&cache_calls==2);
        free(allocations[0]);free(allocations[1]);
    }
    printf("PASS HOST %u actual DMA routine lifecycle cases: stop/reset/arm/on ordering, partial-on/stop errors, RX bit24 still fatal, SS/guard/retirement unchanged.\n",NCASES);
    return 0;
}
