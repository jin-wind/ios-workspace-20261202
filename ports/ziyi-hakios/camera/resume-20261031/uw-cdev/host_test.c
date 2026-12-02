/* Authored HOST fixtures/mocked syscalls only; never opens a camera. */
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "probe_core.h"

struct mock { unsigned opens,closes,selects,full,selected,flags; uint64_t seq,tick,ms; };
enum { BAD_SENSOR=1, SHORT_READ=2, STALE=4, BAD_GUARD=8, BAD_CLOSE=16 };
static struct hakios_camera_frame hdr(unsigned sensor,uint64_t seq,uint64_t tick) {
    struct hakios_camera_frame h={.header_bytes=120,.width=sensor==3?1600:2048,
      .height=sensor==3?928:1536,.format=1,.bayer=sensor==3?0:3,.black=64,
      .sequence=seq,.time=tick,.exposure_lines=100,.line_ns=sensor==3?6375:4921,
      .gain=2048,.gain_unity=256,.gain_max=4096,.frame_lines=8000,
      .frame_lines_min=2600,.frame_lines_max=16000,.margin=48,.sensor=sensor,
      .focus=HAKIOS_CAMERA_NO_FOCUS};
    h.stride=h.width/4*5;memcpy(h.magic,HAKIOS_CAMERA_MAGIC,8);return h;
}
static void fill_raw(const struct hakios_camera_frame *h,uint8_t *raw) {
    for(unsigned y=0;y<h->height;y++)for(unsigned x=0;x<h->width;x+=4){
        uint8_t *g=raw+(size_t)y*h->stride+x/4*5;g[4]=0;
        for(unsigned k=0;k<4;k++){unsigned v=64+(x+y+k)%800;g[k]=v>>2;g[4]|=(v&3)<<(2*k);}
    }
}
static int mo(void *p){struct mock*m=p;m->opens++;return 7;}
static int mc(void *p,int fd){struct mock*m=p;assert(fd==7);m->closes++;return m->flags&BAD_CLOSE?-1:0;}
static long mw(void *p,int fd,const void *b,size_t n){
    struct mock*m=p;const struct hakios_camera_command*c=b;unsigned expected[]={3,3,1,3};
    assert(fd==7 && n==24 && c->command==HAKIOS_CAMERA_SENSOR && !c->bytes && c->b==~0u);
    assert(m->selects<4 && c->a==expected[m->selects]);m->selects++;m->selected=c->a;m->seq=0;return (long)n;
}
static long mr(void *p,int fd,void *b,size_t n){
    struct mock*m=p;assert(fd==7);struct hakios_camera_frame h=hdr(m->selected,++m->seq,++m->tick);
    if(n>120){m->full++;if(m->flags&SHORT_READ)return (long)n-1;
      if(m->flags&STALE)h.sequence--;if(m->flags&BAD_SENSOR)h.sensor=2;
      if(m->flags&BAD_GUARD)((uint8_t*)b)[n]=0;}
    memcpy(b,&h,120);if(n>120)fill_raw(&h,(uint8_t*)b+120);return (long)n;
}
static uint64_t mt(void *p){return ++((struct mock*)p)->ms;}
int main(void){
    uint8_t *a=malloc(UW_ARENA);assert(a);struct uw_stats s;
    struct hakios_camera_frame h=hdr(3,1,1);size_t bytes=(size_t)h.stride*h.height;
    fill_raw(&h,a);assert(uw_header_ok(&h,3));assert(uw_pixels(&h,a,bytes,0xa5,&s));
    assert(s.pixels==1484800 && s.min==64 && s.max==863 && !s.bad_rows);
    assert(!uw_pixels(&h,a,bytes-1,0xa5,&s));
    memset(a,0,bytes);assert(!uw_pixels(&h,a,bytes,0xa5,&s));
    memset(a,0xa5,bytes);assert(!uw_pixels(&h,a,bytes,0xa5,&s));
    memset(a,0x5a,bytes);assert(!uw_pixels(&h,a,bytes,0x5a,&s));
    fill_raw(&h,a);memset(a+bytes/2,0xa5,bytes/2);assert(!uw_pixels(&h,a,bytes,0xa5,&s));
    assert(s.bad_rows==h.height/2);
    h.reserved[0]=0x54534554;assert(!uw_header_ok(&h,3));h.reserved[0]=0;
    h.focus=370;assert(!uw_header_ok(&h,3));h.focus=HAKIOS_CAMERA_NO_FOCUS;
    h.sensor=1;assert(!uw_header_ok(&h,3));
    unsigned cases[]={0,BAD_SENSOR,SHORT_READ,STALE,BAD_GUARD,BAD_CLOSE};
    for(unsigned i=0;i<sizeof(cases)/sizeof(cases[0]);i++){
      struct mock m={.flags=cases[i]};struct uw_io io={&m,mo,mc,mr,mw,mt};
      int result=uw_run(&io,a);assert((result==0)==(cases[i]==0));
      if(!cases[i])assert(m.opens==2 && m.closes==2 && m.selects==4 && m.full==32);
      else assert(m.opens==1 && m.closes==1 && m.selects==1);
    }
    free(a);puts("HOST PASS RAW10/full-length/sentinels/half-frame/synthetic/AF refusal and exact2-open4-phase sequence+fail-closed mocks; NOT native");
    return 0;
}
