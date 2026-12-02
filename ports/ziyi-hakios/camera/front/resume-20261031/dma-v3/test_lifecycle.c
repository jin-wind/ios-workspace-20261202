/* HOST MOCK of the actual one-frame routine. No kernel/device/physical memory.
 * Only callback order and refusal/publication paths are tested here. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "front_dma_layout.h"
typedef uintptr_t vm_offset_t;
typedef uint64_t addr64_t;
#define TRUE 1
#define PAGE_SIZE 16384u
#define round_page(x) (((x)+PAGE_SIZE-1)&~(PAGE_SIZE-1))
#define ZF_BYTES (4u<<20)
#define ZF_IOVA 0x10000000u
#define ZF_FILL 0xa5a5a5a5u
#define VFE(r) (0x10000000u+(r))
#define CSID(r) (0x20000000u+(r))
#define CB(r) (0x30000000u+(r))
#define ZST_DONE_US 500000u
#define ZST_POLL_US 250u
#define ZST_FSR_FAULTS 0x800001feu
struct ziyi_camera_frame {vm_offset_t va;uint64_t pa;uint32_t iova,width,height,stride,bytes,done_addr;bool valid;} ziyi_camera_frame;
struct zf_wait {uint32_t bus0,polls,sof,eof;bool done,ended;};
static struct {vm_offset_t tables;uint64_t tables_pa;} zs;
static struct {bool poison;} zfn_hw;
static bool zf_skip_addr,armed,quiet,mapped;
static unsigned scenario,alloc_calls,addresses,arm_calls,bus_off,teardowns,cache_calls;
static void *allocations[2];
enum {OK,BUFFER_FAIL,TABLE_FAIL,SMMU_FAIL,SETUP_FAIL,EMIT_FAIL,TIMEOUT,WRONG_ADDR,
      FSR_FAULT,BUS_ERROR,TOP0_ERROR,TOP2_ERROR,RX_ERROR,RDI_ERROR,HALT_FAIL,QUIET_FAIL,TAIL_DAMAGE,FSR_FORMAT_ONLY,NCASES};
static void say(const char *fmt,...) {(void)fmt;} /* Never emit native-looking mock log. */
static uint64_t mach_absolute_time(void) {return 12345;}
static bool zf_alloc(vm_offset_t *va,uint64_t *pa,uint32_t bytes,uint32_t align)
{
    assert(alloc_calls<2);alloc_calls++;
    if ((scenario==BUFFER_FAIL && alloc_calls==1)||(scenario==TABLE_FAIL && alloc_calls==2)) return false;
    assert((alloc_calls==1 && bytes==ZF_BYTES && align==(2u<<20)) ||
           (alloc_calls==2 && bytes==PAGE_SIZE && align==PAGE_SIZE));
    void *p=calloc(1,bytes);assert(p);allocations[alloc_calls-1]=p;
    *va=(uintptr_t)p;*pa=0x840000000ULL+alloc_calls*ZF_BYTES;return true;
}
static void zf_tables_fill(const uint64_t *pa,unsigned n) {assert(pa && n==1 && zs.tables && !armed);}
static void flush_dcache64(addr64_t pa,unsigned bytes,int physical)
{assert(pa && bytes==ZF_BYTES && physical);cache_calls++;if (cache_calls>1) assert(quiet && !mapped && !armed);}
static void zf_bus_on(void) {}
static bool zf_smmu_up(void) {mapped=true;return scenario!=SMMU_FAIL;}
static void zf_bus_off(void) {assert(quiet && !mapped);bus_off++;}
static uint32_t rd(uint64_t a)
{
    if (a==VFE(ZC_WM0_ADDR_STATUS_0)) return ZF_IOVA+(scenario==WRONG_ADDR?16:0);
    if (a==VFE(0x40)) return scenario==TOP0_ERROR?ZC_VFE_RDI0_ERROR_IRQ_MASK0:0;
    if (a==VFE(0x48)) return scenario==TOP2_ERROR?ZC_VFE_RDI0_ERROR_IRQ_MASK2:0;
    if (a==CSID(0x20)) return scenario==RX_ERROR?ZC_CSID_RX_FATAL_ERR_MASK:0;
    if (a==CSID(0x30)) return scenario==RDI_ERROR?ZC_CSID_RDI0_FATAL_ERR_MASK:0;
    return 0;
}
static uint32_t zr(uintptr_t a)
{assert(a==CB(0x58));return scenario==FSR_FAULT?2:scenario==FSR_FORMAT_ONLY?0x400:0;}
static void wr(uint64_t a,uint32_t v)
{
    if (a==VFE(ZC_WM0_CFG)) {assert(v==0);armed=false;}
    else assert(a==VFE(ZC_WM0_IMAGE_CFG_1) && v==0);
}
static int zf_emit(void *p,enum zc_block b,uint32_t o,uint32_t v,uint32_t delay)
{
    (void)p;(void)v;assert(b==ZC_VFE && !delay);
    if (!zf_skip_addr && scenario==EMIT_FAIL) return -1;
    if (!zf_skip_addr && o==ZC_WM0_IMAGE_ADDR) addresses++;
    return 0;
}
static bool zf_pipeline_setup(const struct zc_raw10_layout *L,const char **stage)
{
    (void)stage;assert(zf_skip_addr);
    const struct zc_hfr hfr={0,1,0,1};assert(!zc_vfe570_wm0_emit(zf_emit,NULL,L,&hfr));
    return scenario!=SETUP_FAIL;
}
static void zf_vfe_clear(void) {}
static void zf_csid_clear(void) {}
static void zf_arm(const struct zc_raw10_layout *L)
{assert(L->wm_cfg==1 && addresses==1 && !armed);arm_calls++;armed=true;}
static void zf_wait_done(uint64_t timeout,unsigned poll,struct zf_wait *w)
{
    assert(armed && timeout==500000 && poll==250);memset(w,0,sizeof(*w));
    if (scenario==TIMEOUT) return;
    w->done=w->ended=true;w->bus0=ZC_BUS_WM0_DONE;
    if (scenario==BUS_ERROR) w->bus0|=ZC_BUS_ERROR_MASK;
    armed=false; /* Real helper disables WM immediately on DONE/error. */
    uint8_t *data=(uint8_t *)ziyi_camera_frame.va;
    for (unsigned y=0;y<ZFD_HEIGHT;y++) {memset(data+(size_t)y*ZFD_STRIDE,0x35,ZFD_ROW_BYTES);memset(data+(size_t)y*ZFD_STRIDE+ZFD_ROW_BYTES,0xcd,8);}
    if (scenario==TAIL_DAMAGE) data[ZFD_SPAN_BYTES]=0;
}
static bool zf_rdi_halt(unsigned poll,unsigned count)
{assert(poll==100 && count==2000 && !armed);return scenario!=HALT_FAIL;}
static bool zf_teardown(void)
{assert(!armed);teardowns++;quiet=scenario!=QUIET_FAIL;if (quiet) mapped=false;return quiet;}
#include "front_dma_probe.inc"
int main(void)
{
    for (scenario=0;scenario<NCASES;scenario++) {
        memset(&ziyi_camera_frame,0,sizeof(ziyi_camera_frame));memset(&zs,0,sizeof(zs));zfn_hw.poison=false;
        memset(allocations,0,sizeof(allocations));armed=quiet=mapped=zf_skip_addr=false;
        alloc_calls=addresses=arm_calls=bus_off=teardowns=cache_calls=0;zfd_requested=1;
        bool result=zfd_capture_one();bool expected=scenario==OK || scenario==FSR_FORMAT_ONLY;
        assert(result==expected && ziyi_camera_frame.valid==expected && zfd_clean==expected);
        assert(teardowns==1 && addresses<=1 && arm_calls<=1 && !zf_skip_addr && !armed);
        if (scenario==QUIET_FAIL) assert(zfn_hw.poison && mapped && !bus_off && cache_calls==1);
        else assert(!zfn_hw.poison && !mapped && bus_off==1);
        if (result) {
            assert(ziyi_camera_frame.bytes==1875968 && ziyi_camera_frame.stride==2048 && ziyi_camera_frame.done_addr==ZF_IOVA);
            const uint8_t *p=(const uint8_t *)ziyi_camera_frame.va;
            for (unsigned y=0;y<916;y++) {assert(p[(size_t)y*2048]==0x35);for (unsigned x=2040;x<2048;x++) assert(!p[(size_t)y*2048+x]);}
            assert(cache_calls==2);
        }
        free(allocations[0]);free(allocations[1]);
    }
    printf("HOST MOCK ONLY: %u lifecycle cases; one address, allocation/setup/timeouts/errors/retirement/guard/publication tested. No native MMIO or DMA.\n",NCASES);
    return 0;
}
