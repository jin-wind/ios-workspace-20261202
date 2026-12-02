/* HOST ONLY synthetic wire fixtures, not physical registry/sensor data. */
#include "ssa_probe.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks,sends,delivered;
#define C(x) do{checks++;if(!(x)){fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x);exit(1);}}while(0)
struct buf {uint8_t b[4096];size_t n;};
static void byte(struct buf *b,unsigned v){C(b->n<sizeof(b->b));b->b[b->n++]=(uint8_t)v;}
static void raw(struct buf *b,uint64_t v,unsigned n){for(unsigned i=0;i<n;i++)byte(b,(unsigned)(v>>(8*i)));}
static void vi(struct buf *b,uint64_t v){do{unsigned c=v&127;v>>=7;byte(b,c|(v?128:0));}while(v);}
static void scalar(struct buf *b,unsigned id,unsigned wire,uint64_t v){vi(b,id*8+wire);if(!wire)vi(b,v);else raw(b,v,wire==1?8:4);}
static void blob(struct buf *b,unsigned id,const uint8_t *p,size_t n){vi(b,id*8+2);vi(b,n);for(size_t i=0;i<n;i++)byte(b,p[i]);}
static void sub(struct buf *b,unsigned id,const struct buf *in){blob(b,id,in->b,in->n);}
static const ssc_suid mock_uid={0x1122,0x3344};
static struct buf attributes(unsigned intwire,unsigned available){
 struct buf a={0};
 for(unsigned id=0;id<=21;id++){
  if(id!=0&&id!=1&&id!=2&&id!=3&&id!=6&&id!=16&&id!=21)continue;
  struct buf attr={0},values={0},d={0};scalar(&attr,1,0,id);
  if(id<=2){const char *s=id==0?"HOST-MOCK":id==1?"TEST-NOT-HARDWARE":"accel";blob(&d,2,(const uint8_t*)s,strlen(s));}
  if(id==3||id==21)scalar(&d,5,0,id==21?1:available);
  if(id==16)scalar(&d,4,intwire,0);
  if(id==6){scalar(&d,3,5,0x41c80000);sub(&values,1,&d);d.n=0;scalar(&d,3,5,0x41480000);}
  sub(&values,1,&d);sub(&attr,2,&values);sub(&a,1,&attr);
 }return a;
}
static struct buf sample(unsigned packed,uint32_t x){
 struct buf b={0};if(packed){struct buf d={0};raw(&d,x,4);raw(&d,0xc0000000,4);raw(&d,0x411ccccd,4);sub(&b,1,&d);}
 else {scalar(&b,1,5,x);scalar(&b,1,5,0xc0000000);scalar(&b,1,5,0x411ccccd);}
 scalar(&b,2,0,3);return b;
}
static struct buf report(ssc_suid uid,unsigned id,uint64_t ticks,const struct buf *payload,uint64_t client){
 struct buf u={0},e={0},pb={0},q={0};
 scalar(&u,1,1,uid.low);scalar(&u,2,1,uid.high);sub(&pb,1,&u);
 scalar(&e,1,5,id);scalar(&e,2,1,ticks);sub(&e,3,payload);sub(&pb,2,&e);
 byte(&q,4);raw(&q,0,2);raw(&q,SSC_JUMBO_REPORT,2);raw(&q,pb.n+16,2);
 byte(&q,1);raw(&q,8,2);raw(&q,client,8);byte(&q,2);raw(&q,pb.n+2,2);raw(&q,pb.n,2);
 for(size_t i=0;i<pb.n;i++)byte(&q,pb.b[i]);return q;
}
static void receive(struct ssa_probe *p,struct buf b,uint64_t ms){ssa_receive(p,5,99,1,SSA_PORT,b.b,b.n,ms);}
static void ack(struct ssa_probe *p,uint64_t client,uint64_t ms){
 struct buf q={0};byte(&q,2);raw(&q,p->transaction,2);raw(&q,SSC_REQUEST,2);raw(&q,25,2);
 byte(&q,2);raw(&q,4,2);raw(&q,0,4);byte(&q,16);raw(&q,8,2);raw(&q,client,8);byte(&q,17);raw(&q,4,2);raw(&q,0,4);
 receive(p,q,ms);
}
static int send_(void *unused,uint32_t kind,uint32_t from,uint32_t node,uint32_t port,const void *b,uint32_t n){
 (void)unused;C(from==SSA_PORT&&node==5);C(kind==1||kind==6);
 C(port==(kind==1?99:0xfffffffeu));C(b&&n);sends++;return 0;
}
static void on_sample(void *u,const struct ssa_sample *s){(void)u;C(s->status==3&&s->timestamp);delivered++;}
static struct ssa_io io={NULL,send_,NULL,on_sample};
static struct ssa_probe p;
static void start(void){C(ssa_begin(&p,&io,1,1,5,99,mock_uid,100)==0);ssa_tick(&p,100);C(p.phase==SSA_ATTR&&p.tx==1);}
static int old_probe_cases(void){
 uint8_t req[80]={0};size_t n=88;
 C(ssa_request(mock_uid,SSA_ATTR_REQ,0,req,sizeof(req),&n)==0&&n==42);
 C(req[0]==1&&req[1]==35&&req[3]==33&&req[25]==21&&req[26]==1);
 C(req[36]==34&&req[37]==0&&req[38]==0x10&&req[39]==1&&req[41]==1);
 C(ssa_request(mock_uid,SSA_CONFIG,0x41480000,req,sizeof(req),&n)==0&&n==49);
 C(req[36]==34&&req[37]==7&&req[38]==18&&req[39]==5&&req[40]==13&&req[44]==0x41);
 C(ssa_request(mock_uid,SSA_CONFIG,0x7fc00000,req,sizeof(req),&n)<0&&n==0);
 C(ssa_request((ssc_suid){0,0},SSA_ATTR_REQ,0,req,sizeof(req),&n)<0);
 C(ssa_request((ssc_suid){SSC_LOOKUP_UID,SSC_LOOKUP_UID},SSA_ATTR_REQ,0,req,sizeof(req),&n)<0);
 struct ssa_attrs a;for(unsigned wire=0;wire<2;wire++){
  struct buf b=attributes(wire,1);C(ssa_attrs_decode(b.b,b.n,&a)==0);C(ssa_pick_rate(&a)==0x41480000);
  C(a.integer_wire_mask==(1u<<wire));C(!strcmp(a.name,"HOST-MOCK")&&a.physical);
  struct ssa_attrs old=a;b.b[b.n-1]=0x80;C(ssa_attrs_decode(b.b,b.n,&a)<0);C(!memcmp(&old,&a,sizeof(a)));
 }
 struct buf unavailable=attributes(0,0);C(ssa_attrs_decode(unavailable.b,unavailable.n,&a)==0&&ssa_pick_rate(&a)==0);
 struct ssa_sample s;for(unsigned packed=0;packed<2;packed++){
  struct buf b=sample(packed,0x3f800000);C(ssa_sample_decode(b.b,b.n,1000,&s)==0);C(s.xyz[0]==0x3f800000&&s.status==3);
  struct ssa_sample old=s;b=sample(packed,0x7f800000);C(ssa_sample_decode(b.b,b.n,1000,&s)<0);C(!memcmp(&old,&s,sizeof(s)));
 }
 C(ssa_begin(&p,&io,0,0,0,0,mock_uid,100)==0);ssa_tick(&p,100);C(!sends&&p.phase==SSA_OFF);
 C(ssa_begin(&p,&io,1,1,1,99,mock_uid,100)<0);
 start();struct buf attr=attributes(0,1);receive(&p,report(mock_uid,SSA_ATTR_EVENT,1,&attr,0),101);
 C(p.have_attrs&&!p.ack);ssa_tick(&p,102);C(p.tx==1);ack(&p,0,103);ssa_tick(&p,104);
 C(p.phase==SSA_STREAM_CONFIG&&p.tx==2&&p.rate==0x41480000);
 struct buf b=sample(1,0x3f800000);receive(&p,report(mock_uid,SSA_SAMPLE_EVENT,900,&b,0),105);C(p.pre_ack==1&&!p.samples);
 ack(&p,0,106);ssa_tick(&p,107);C(p.phase==SSA_STREAM);
 for(unsigned i=0;i<8;i++)receive(&p,report(mock_uid,SSA_SAMPLE_EVENT,1000+i,&b,0),108+i);
 C(p.samples==8&&p.reliable==8&&delivered==8);ssa_tick(&p,120);C(p.phase==SSA_DISABLING&&p.tx==3);
 ack(&p,0,121);ssa_tick(&p,122);C(p.phase==SSA_DONE&&p.disable_ack&&p.closes==1&&!p.live);
 start();struct buf other=report((ssc_suid){9,9},SSA_ATTR_EVENT,1,&attr,0);receive(&p,other,101);C(p.ignored==1&&!p.have_attrs);
 receive(&p,report(mock_uid,SSA_ATTR_EVENT,1,&attr,9),102);ack(&p,0,103);C(p.phase==SSA_CLOSE);
 ssa_tick(&p,104);C(p.phase==SSA_DONE&&p.closes==1&&!p.config_sent);
 start();ssa_tick(&p,1600);C(p.phase==SSA_DONE&&!strcmp(p.reason,"request-ack-timeout"));
 start();ack(&p,0,101);receive(&p,report(mock_uid,SSA_ATTR_EVENT,1,&unavailable,0),102);ssa_tick(&p,103);
 C(p.phase==SSA_DONE&&!p.config_sent&&p.tx==1);
 start();ssa_abort(&p,"HOST-shutdown-test");unsigned old=sends;ssa_tick(&p,200);C(sends==old&&p.live&&p.phase==SSA_DONE);
 printf("PASS %u HOST checks (includes fixture byte bounds); native attributes/sample/HID NOT tested\n",checks);return 0;
}

static int live_send(void *u,uint32_t k,uint32_t from,uint32_t node,uint32_t port,const void *b,uint32_t n){
 (void)u;(void)node;(void)port;C(from==0x5501);C((k==1||k==6)&&b&&n);return 0;}
int main(void){old_probe_cases();
 struct ssa_probe v;struct ssa_io ops={NULL,live_send,NULL,NULL};
 C(ssa_begin(&v,&ops,1,1,5,99,mock_uid,100)==0);
 C(v.local_port==SSA_PORT&&v.max_samples==8&&v.stream_limit_ms==3000&&v.work_limit_ms==10000);
 v.local_port=0x5501;v.max_samples=4096;v.stream_limit_ms=60000;v.work_limit_ms=65000;
 v.phase=SSA_STREAM;v.stream_ms=100;v.config_sent=1;v.live=1;v.samples=100;v.rate=0x42480000;
 ssa_tick(&v,20100);C(v.phase==SSA_STREAM); /* old10s gate does not truncate explicit live mode */
 ssa_receive(&v,5,99,1,SSA_PORT,NULL,0,20101);C(v.ignored==1&&v.phase==SSA_STREAM);
 ssa_finish(&v,"consumer-stop");ssa_tick(&v,20102);C(v.phase==SSA_DISABLING&&v.sent);
 v.ack=1;ssa_tick(&v,20103);C(v.phase==SSA_DONE&&!v.live&&v.disable_ack&&v.closes==1);
 puts("PASS live session fresh-port/limits/graceful-stop checks; keep0 defaults still pass");return 0;}
