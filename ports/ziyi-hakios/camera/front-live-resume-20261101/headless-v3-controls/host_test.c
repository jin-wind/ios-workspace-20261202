#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "probe_core.h"
#include "mode_ok.inc"
struct mock {unsigned opens,closes,selects,commands,reads,epoch,delay;uint32_t cit,fll,code,ncit,nfll,ncode;uint64_t seq,time,ms;unsigned fail;};
enum {BAD_HEADER=1,SHORT_READ=2,BAD_PAD=3,STALE_EPOCH=4,BAD_WRITE=5,BAD_CLOSE=6};
static int mo(void*v){struct mock*m=v;m->opens++;return 7;}
static int mc(void*v,int fd){struct mock*m=v;assert(fd==7);m->closes++;return m->fail==BAD_CLOSE?-1:0;}
static long mw(void*v,int fd,const void*p,size_t n){
 struct mock*m=v;const struct hakios_camera_command*c=p;assert(fd==7&&n==24);
 if(c->command==HAKIOS_CAMERA_SENSOR){assert(c->a==2);m->selects++;m->seq=m->epoch=0;m->cit=256;m->fll=1654;m->code=32;m->delay=0;return n;}
 if(c->command==HAKIOS_CAMERA_FOCUS){errno=45;return -1;}
 assert(c->command==HAKIOS_CAMERA_EXPOSURE);if(c->b%32){errno=34;return -1;}
 if(m->fail==BAD_WRITE){errno=5;return -1;}
 m->commands++;m->ncit=c->a;m->nfll=c->c;m->ncode=c->b/32;m->delay=2;return n;
}
static void fill(uint8_t*p){for(unsigned y=0;y<FR_H;y++){for(unsigned x=0;x<FR_ROW;x+=5){memset(p+y*FR_STRIDE+x,16,4);p[y*FR_STRIDE+x+4]=0;}memset(p+y*FR_STRIDE+FR_ROW,0,8);}}
static long mr(void*v,int fd,void*p,size_t n){
 struct mock*m=v;assert(fd==7&&n==FR_BYTES);m->reads++;
 if(m->fail==SHORT_READ)return n-1;
 if(m->delay&&m->fail!=STALE_EPOCH){if(--m->delay==0){m->epoch++;m->cit=m->ncit;m->fll=m->nfll;m->code=m->ncode;}}
 struct hakios_camera_frame h={.header_bytes=120,.width=FR_W,.height=FR_H,.stride=FR_STRIDE,.format=1,.bayer=1,.black=64,
  .sequence=++m->seq,.time=++m->time,.line_ns=5029,.gain_unity=1024,.gain_max=16384,.frame_lines_min=1654,.frame_lines_max=3308,
  .margin=20,.sensor=2,.focus=HAKIOS_CAMERA_NO_FOCUS,.reserved={0,11,m->code,m->fll<<16|m->cit,m->epoch}};
 memcpy(h.magic,HAKIOS_CAMERA_MAGIC,8);if(m->fail==BAD_HEADER)h.exposure_lines=m->cit; /* fake effective claim must fail */
 memcpy(p,&h,120);fill((uint8_t*)p+120);if(m->fail==BAD_PAD)((uint8_t*)p)[120+FR_ROW]=1;return n;
}
static uint64_t mt(void*v){return ++((struct mock*)v)->ms;}
int main(void){
 uint8_t*a=malloc(FR_ARENA);assert(a);
 struct ziyi_camdev_mode mode={.width=1632,.height=916,.stride=2048,.bayer=1,.black=64,.line_ns=5029,.gain_unity=1024,.gain_max=16384,
 .frame_lines_min=1654,.frame_lines_max=3308,.margin=20,.focus=HAKIOS_CAMERA_NO_FOCUS,.metadata_flags=11};assert(mode_ok(&mode));
 for(unsigned f=0;f<=6;f++){
  struct mock m={.fail=f};struct fr_io io={&m,mo,mc,mr,mw,mt};int rc=fc_run(&io,a);assert((rc==0)==!f);
  if(!f){assert(m.opens==2&&m.closes==2&&m.commands==6&&m.reads==42&&fc_records_n==42);
   for(unsigned i=0;i<8;i++)assert(fc_summary[i].frames==fc_steps[i].samples&&fc_summary[i].signal==0);
  }else assert(m.opens==1&&m.closes==1);
 }
 free(a);puts("HOST PASS actual reader: 36 target-epoch frames + six old queued frames, flat RAW accepted without optical PASS, fake-effective/short/pad/stale/NACK/close failures; NOT native");return 0;
}
