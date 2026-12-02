/* HOST only: actual merged dispatch/lease functions; no MMIO or transport model PASS. */
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include <time.h>
#include <sys/types.h>
#include "ziyi_camdev.h"
#include "ziyi_macro_live_metadata.h"
#include "ziyi_macro_dma/macro_dma_layout.h"
#include "ziyi_front_dma/front_dma_layout.h"
#include "hakios.camera.h"
#include "ziyi_front_controls/gd2_controls.c"
#include "ziyi_front_controls/gd2_transaction.h"
#define ZML_META_STOCK_READBACK (1u<<8)
#define ZST_NBUF 3u
#define ZST_UNITY 1024u
#define ZST_GAIN_MAX (16u*1024u)
#define NSEC_PER_MSEC 1000000u
#define MAX_FRAME_BYTES (32u<<20)
#define PZERO 0
#define TRUE 1
#define ZIYI_AF_PROFILE_READY 1
#define lck_mtx_lock(p) ((void)(p))
#define lck_mtx_unlock(p) ((void)(p))
#define wakeup(p) ((void)(p))
typedef uintptr_t vm_offset_t;
typedef int64_t user_ssize_t;
static int zst_lock,cd_lock,focus_calls,alloc_calls,register_calls;
static uint64_t now,zst_af_after;
static uint32_t zfl_gain_code=0x20,zml_gain_code=ZML_STOCK_GAIN_RAW;
static bool controls_enabled,front_enabled=true,macro_enabled=true;
static void say(const char *fmt,...){(void)fmt;}
static uint64_t mach_absolute_time(void){return ++now;}
static uint64_t zst_abs_ns(uint64_t n){return n;}
static uint64_t zst_ns(uint64_t n){return n;}
#define msleep(a,b,c,d,e) ((void)(a),(void)(b),(void)(c),(void)(d),(void)(e),now+=100000000u,0)
enum {ZB_FREE,ZB_DMA,ZB_READY,ZB_HELD};
static bool zfl_controls_profile(void){return controls_enabled;}
static bool zfl_enabled(void){return front_enabled;}
static bool zml_enabled(void){return macro_enabled;}
static int zst_set_focus(uint32_t p){(void)p;focus_calls++;return 0;}
static unsigned zst_uw_level(void){return 1;}
static bool zst_alloc(void){alloc_calls++;return true;}
static const struct {uint32_t index,width,height;} zcam_imx355={3,1600,928};
/* Not executed in this software-only fixture. Power/start/stop are arm64-TU checked. */
static int zst_start(uint32_t i,struct ziyi_camdev_mode *m){(void)i;(void)m;abort();}
static void zst_stop(void){abort();}
struct uio {struct hakios_camera_command command;size_t resid;};
static user_ssize_t uio_resid(struct uio *u){return (user_ssize_t)u->resid;}
static int uiomove(caddr_t p,int n,struct uio *u){assert(n==24);memcpy(p,&u->command,n);u->resid-=n;return 0;}
static const struct ziyi_camdev_backend *cd_backend;
static uint32_t cd_selected,cd_running_sensor;static bool cd_running;static struct ziyi_camdev_mode cd_mode;
static struct {uint32_t lines,gain,frame_lines,focus;bool pending,focus_pending;} cd_ask;
int ziyi_camdev_register(const struct ziyi_camdev_backend *b){register_calls++;cd_backend=b;return 0;}

#include "merged-functions.inc"

static int command(unsigned kind,unsigned a,unsigned b,unsigned c)
{
    struct uio u={.command={.command=kind,.a=a,.b=b,.c=c},.resid=24};
    return camdev_write(0,&u,0);
}
int main(void)
{
    _Static_assert(sizeof(struct hakios_camera_frame)==120,"RWFRAME1 ABI");
    controls_enabled=true;zst_init();
    assert(register_calls==1&&alloc_calls==1&&cd_backend==&zst_backend);
    assert(zst_backend.sensors==0x1e&&zst_backend.fixed_exposure_sensors==(1u<<4));
    assert(zst_backend.checked_exposure_sensors==(1u<<2));
    assert(zst_backend.no_focus_sensors==((1u<<2)|(1u<<4)));
    assert(zst_backend.check_exposure==zfl_validate_exposure);
    struct ziyi_camdev_mode m=zml_mode();assert(mode_ok(&m)&&m.metadata_flags==0x107);

    zst.running=zst.front=true;zst.macro=false;zst.mode=m;
    assert(!zst_set_exposure(1024,4096,1654)&&zst.ask_pending&&zst.ask_lines==1024&&zst.ask_gain==4096);
    assert(zst_set_exposure(256,1024,1654)==EBUSY&&zst.ask_lines==1024);
    zst.ask_pending=false;
    assert(zst_set_exposure(1024,1025,1654)==ERANGE&&!zst.ask_pending);
    zst.stop_req=true;assert(zst_set_exposure(256,1024,1654)==EAGAIN);zst.stop_req=false;
    zst.fault=true;assert(zst_set_exposure(256,1024,1654)==EIO);zst.fault=false;
    controls_enabled=false;assert(zst_set_exposure(256,1024,1654)==ENOTSUP);controls_enabled=true;

    zst.gen=3;zst.st[0]=ZB_READY;zst.seq[0]=1;zst.time[0]=42;zst.va[0]=0x1000;
    zst.front_control[0]=(struct zfl_control_stamp){.epoch=7,.gain_code=128,.cit_fll=(1654u<<16)|1024};
    struct ziyi_camdev_frame a={0},b={0};assert(!zst_get_frame(0,0,&a));
    assert(a.control_epoch==7&&a.control_readback==((1654u<<16)|1024)&&a.sensor_gain_code==128&&!a.dma);
    zfl_gain_code=999; /* changing global metadata must NOT relabel this HELD front frame */
    zst.st[1]=ZB_READY;zst.seq[1]=2;zst.time[1]=43;zst.va[1]=0x2000;
    zst.front_control[1]=(struct zfl_control_stamp){.epoch=8,.gain_code=32,.cit_fll=(1654u<<16)|256};
    assert(!zst_get_frame(1,0,&b));assert(a.control_epoch==7&&b.control_epoch==8&&b.sensor_gain_code==32);
    struct ziyi_camdev_frame stale=a;stale.cookie=(void *)(uintptr_t)((2u<<8)|1);
    zst_put_frame(&stale);assert(zst.st[0]==ZB_HELD);zst_put_frame(&a);zst_put_frame(&b);
    assert(zst.st[0]==ZB_FREE&&zst.st[1]==ZB_FREE);

    zst.front=false;zst.macro=true;zst.st[0]=ZB_READY;zst.seq[0]=3;zst.time[0]=44;
    zst.lines[0]=1149;zst.fll[0]=1268;zst.macro_guard[0]=true;
    memset(&a,0xff,sizeof(a));assert(!zst_get_frame(2,0,&a));
    assert(!a.control_epoch&&!a.control_readback&&a.sensor_gain_code==0x400&&!a.dma);
    assert(a.exposure_lines==1149&&a.frame_lines==1268&&a.gain==0);
    zst_put_frame(&a);assert(zst_set_exposure(256,1024,1268)==ENOTSUP&&!zst.ask_pending);
    assert(zst_focus_dispatch(331)==ENOTSUP&&!focus_calls);

    cd_selected=cd_running_sensor=1;cd_running=true;cd_mode.focus=331;
    assert(!command(HAKIOS_CAMERA_EXPOSURE,100,1024,0)&&cd_ask.pending);
    assert(!command(HAKIOS_CAMERA_FOCUS,331,0,0)&&cd_ask.focus_pending);
    assert(!command(HAKIOS_CAMERA_SENSOR,4,~0u,0)&&cd_selected==4&&!cd_ask.pending&&!cd_ask.focus_pending);
    assert(command(HAKIOS_CAMERA_EXPOSURE,1149,1024,1268)==ENOTSUP&&!cd_ask.pending);
    assert(command(HAKIOS_CAMERA_FOCUS,331,0,0)==ENOTSUP&&!cd_ask.focus_pending);
    assert(command(HAKIOS_CAMERA_SENSOR,5,0,0)==EINVAL&&cd_selected==4);
    assert(!command(HAKIOS_CAMERA_SENSOR,2,~0u,0));
    assert(command(HAKIOS_CAMERA_EXPOSURE,1024,1025,1654)==ERANGE&&!cd_ask.pending);
    assert(command(HAKIOS_CAMERA_EXPOSURE,1024,4096,1654)==EAGAIN&&!cd_ask.pending);
    cd_running_sensor=2; /* model the existing deferred switch completing on read */
    assert(!command(HAKIOS_CAMERA_EXPOSURE,1024,4096,1654)&&cd_ask.pending);
    assert(command(HAKIOS_CAMERA_FOCUS,331,0,0)==ENOTSUP);
    assert(!command(HAKIOS_CAMERA_SENSOR,4,~0u,0)&&!cd_ask.pending&&!cd_ask.focus_pending);
    assert(!command(HAKIOS_CAMERA_SENSOR,3,~0u,0));
    assert(!command(HAKIOS_CAMERA_EXPOSURE,100,1024,0)&&cd_ask.pending);
    zst.macro=zst.front=false;zst.mode=(struct ziyi_camdev_mode){.frame_lines_min=6772,.frame_lines_max=13544,.margin=48};
    assert(!zst_set_exposure(99999,99999,0)&&zst.ask_lines==13496&&zst.ask_gain==16384);
    assert(!zst_focus_dispatch(331)&&focus_calls==1);
    puts("HOST PASS merged v3 contracts: one backend; macro fixed-stock/no controls; actual front validation + per-buffer epochs retained; stale leases protected; rear bounds unchanged. NOT native.");
}
