/* Authored HOST fixtures; no camera/device opened. Reuses the cdev tool's IO mocks. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "probe_core.h"
#include "mode_ok.inc" /* extracted unchanged from the actual candidate camdev */
struct mock {unsigned opens,closes,selects,full,control,flags;uint64_t seq,tick,ms;};
enum {BAD_SENSOR=1,SHORT_READ=2,STALE_SEQ=4,BAD_GUARD=8,BAD_CLOSE=16,BAD_PAD=32,FAKE_CONTROL_OK=64,STALE_TIME=128};
static struct hakios_camera_frame hdr(uint64_t seq,uint64_t tick) {
    struct hakios_camera_frame h={.header_bytes=120,.width=FR_W,.height=FR_H,.stride=FR_STRIDE,
        .format=1,.bayer=ZFL_BAYER,.black=ZFL_BLACK,.sequence=seq,.time=tick,.exposure_lines=ZFL_STOCK_CIT,
        .line_ns=ZFL_NOMINAL_LINE_NS,.gain=0,.gain_unity=ZFL_GAIN_UNITY,.gain_max=ZFL_GAIN_MAX,
        .frame_lines=ZFL_FLL,.frame_lines_min=ZFL_FLL,.frame_lines_max=ZFL_FLL,.margin=ZFL_MARGIN,
        .sensor=2,.focus=HAKIOS_CAMERA_NO_FOCUS,.reserved={0,7,0x20,0,0}};
    memcpy(h.magic,HAKIOS_CAMERA_MAGIC,8);return h;
}
static void raw(uint8_t *p) {
    for(unsigned y=0;y<FR_H;y++) {
        for(unsigned x=0;x<FR_ROW;x+=5){memset(p+(size_t)y*FR_STRIDE+x,16,4);p[(size_t)y*FR_STRIDE+x+4]=0;}
        memset(p+(size_t)y*FR_STRIDE+FR_ROW,0,8);
    }
}
static int mo(void *p){struct mock*m=p;m->opens++;return 7;}
static int mc(void*p,int fd){struct mock*m=p;assert(fd==7);m->closes++;return m->flags&BAD_CLOSE?-1:0;}
static long mw(void*p,int fd,const void*b,size_t n) {
    struct mock*m=p;const struct hakios_camera_command*c=b;assert(fd==7&&n==24&&!c->bytes);
    if(c->command==HAKIOS_CAMERA_SENSOR){assert(c->a==2&&c->b==~0u);m->selects++;m->seq=0;return n;}
    assert(c->command==HAKIOS_CAMERA_EXPOSURE||c->command==HAKIOS_CAMERA_FOCUS);m->control++;
    errno=FR_ENOTSUP;return m->flags&FAKE_CONTROL_OK?(long)n:-1;
}
static long mr(void*p,int fd,void*b,size_t n) {
    struct mock*m=p;assert(fd==7&&n==FR_BYTES);m->full++;
    if(m->flags&SHORT_READ)return (long)n-1;
    struct hakios_camera_frame h=hdr(++m->seq,++m->tick);
    if(m->flags&BAD_SENSOR)h.sensor=1;
    if(m->flags&STALE_SEQ)h.sequence--;
    if(m->flags&STALE_TIME)h.time=1;
    memcpy(b,&h,120);raw((uint8_t*)b+120);
    if(m->flags&BAD_PAD)((uint8_t*)b)[120+FR_ROW]=0xcc;
    if(m->flags&BAD_GUARD)((uint8_t*)b)[n]=0;
    return n;
}
static uint64_t mt(void*p){return ++((struct mock*)p)->ms;}
int main(void){
    uint8_t*a=malloc(FR_ARENA);assert(a);struct fr_stats s;
    struct hakios_camera_frame h=hdr(1,1);assert(fr_header_ok(&h));
    struct ziyi_camdev_mode mode={.width=h.width,.height=h.height,.stride=h.stride,.bayer=h.bayer,.black=h.black,
      .line_ns=h.line_ns,.gain_unity=h.gain_unity,.gain_max=h.gain_max,.frame_lines_min=h.frame_lines_min,
      .frame_lines_max=h.frame_lines_max,.margin=h.margin,.focus=h.focus,.metadata_flags=h.reserved[1]};
    assert(mode_ok(&mode)); /* gain=0 is frame data, not an illegal mode */
    h.reserved[1]=0;assert(!fr_header_ok(&h));h.reserved[1]=7;
    h.gain=1;assert(!fr_header_ok(&h));h.gain=0;
    h.reserved[0]=0x54534554;assert(!fr_header_ok(&h));h.reserved[0]=0;
    raw(a);assert(fr_pixels(a,FR_SPAN,0xa5,&s));assert(s.pixels==1494912 && s.half[0].min==64 && s.half[1].max==64);
    uint32_t active=s.hash,top=s.half[0].hash,bottom=s.half[1].hash;
    a[FR_ROW]=255;assert(!fr_pixels(a,FR_SPAN,0xa5,&s));assert(s.hash==active&&s.half[0].hash==top&&s.half[1].hash==bottom&&s.pad_nonzero==1);
    assert(!fr_pixels(a,FR_SPAN-1,0xa5,&s));
    const unsigned cases[]={0,BAD_SENSOR,SHORT_READ,STALE_SEQ,BAD_GUARD,BAD_CLOSE,BAD_PAD,FAKE_CONTROL_OK,STALE_TIME};
    for(unsigned i=0;i<sizeof(cases)/sizeof(cases[0]);i++) {
        struct mock m={.flags=cases[i]};struct fr_io io={&m,mo,mc,mr,mw,mt};
        int rc=fr_run(&io,a);assert((rc==0)==!cases[i]);
        if(!cases[i])assert(m.opens==2&&m.closes==2&&m.selects==2&&m.full==6&&m.control==4&&fr_receipt_count==6);
        else assert(m.opens==1&&m.closes==1&&m.selects==1);
    }
    free(a);puts("HOST PASS reader: mode_ok, UNKNOWN-gain protocol, flat64 accepted, active/half/padding separation, exact2x3 and failure cleanup mocks; NOT native");
    return 0;
}
