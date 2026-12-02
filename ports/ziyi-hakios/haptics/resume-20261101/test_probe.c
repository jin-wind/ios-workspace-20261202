#include <stdio.h>
#include <assert.h>
#include <string.h>
#include "probe_core.h"
#include "ziyi_haptic_queue.h"
/* Real queue policy, mocked syscall/MMIO/time. No host device access. */
struct model {struct zhq q;struct zhq_request active;uint64_t now,started;unsigned mode,opens,closes,writes,stops;int error;};
static void advance(struct model*m){
 if(m->mode==5)return;
 if(zhq_take(&m->q,m->now*1000,&m->active)){m->q.go_attempts++;m->started=m->now;}
 if(m->q.active&&m->now-m->started>=55&&m->mode!=13)
  zhq_finish(&m->q,&m->active,m->now*1000,m->mode==6?7:0,false,m->mode==7?1:0x881,m->mode==14?110000:55000);
}
static int op(void*v,bool writable){struct model*m=v;(void)writable;
 if(m->mode==1){m->error=16;return -1;}if(m->mode==15||m->now<100){m->error=2;return -1;}
 if(m->mode==12&&m->closes){m->error=6;return -1;}
 if(!zhq_open(&m->q)){m->error=16;return -1;}m->opens++;return 7;
}
static int cl(void*v,int fd){struct model*m=v;assert(fd==7);zhq_close(&m->q);m->closes++;return m->mode==11?-1:0;}
static long wr(void*v,int fd,const void*p,size_t n){struct model*m=v;assert(fd==7&&n==4);const int16_t*b=p;assert(b[0]==16384&&b[1]==-16384);m->writes++;assert(m->writes==1);
 if(m->mode!=5)assert(zhq_pcm(&m->q,m->q.epoch,16384,m->now*1000,4));return m->mode==4?2:4;
}
static int st(void*v,int fd,struct ziyi_haptic_status*s){struct model*m=v;assert(fd==7);advance(m);
 if(m->mode==9&&m->writes){m->error=5;return -1;}
 *s=(struct ziyi_haptic_status){.version=m->mode==2?2:1,.size=128,.capabilities=1,.max_ms=100,.gain_cap=m->mode==3?0x80:0x20,.queue_capacity=4,
 .flags=(m->q.ready?1:0)|(m->q.active?2:0)|(m->q.fault?4:0)|(m->q.opened?8:0),.queued=m->q.count,
 .accepted=m->q.accepted,.coalesced=m->q.coalesced,.dropped=m->q.dropped,.started=m->q.started,.go_attempts=m->q.go_attempts,
 .completed=m->q.completed,.cancelled=m->q.cancelled,.pcm_bytes=m->q.pcm_bytes,.last_seq=m->q.next_seq,.completed_seq=m->q.completed_seq,
 .last_duration_us=m->q.last_duration_us,.last_states=m->q.last_states,.last_error=m->q.last_error};
 if(m->mode==8&&m->closes)s->go_attempts++;return 0;
}
static int sp(void*v,int fd){struct model*m=v;assert(fd==7);m->stops++;zhq_stop(&m->q);if(m->mode==10){m->error=5;return -1;}return 0;}
static int er(void*v){return ((struct model*)v)->error;}
static uint64_t now(void*v){return ((struct model*)v)->now;}
static void wait_(void*v,unsigned ms){struct model*m=v;m->now+=ms;advance(m);}
int main(void){
 for(unsigned mode=0;mode<16;mode++){
  struct model m={.mode=mode};m.q.ready=true;struct hp_io io={&m,op,cl,wr,st,sp,er,now,wait_};int rc=hp_run(&io);
  assert((rc==0)==(mode==0));assert(m.writes<=1&&!m.q.opened);assert(m.now<=22000);
  if(!mode)assert(m.opens==2&&m.closes==2&&m.writes==1&&m.stops==1&&m.q.completed==1&&m.q.go_attempts==1&&!m.q.active&&!m.q.count);
 }
 puts("HOST PASS actual one-onset reader + frozen queue: success/15 failure cases; no retry, no-op success rejected, cleanclose checked; NOT native or felt PASS");return 0;
}
