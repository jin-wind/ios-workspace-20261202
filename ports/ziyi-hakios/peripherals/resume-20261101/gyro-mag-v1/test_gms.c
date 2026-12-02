/* HOST wire fixtures ONLY. These UIDs/values never enter a phone image. */
#include "gms_probe.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks,sends,ends,queries[2],closes[4],fail_close;
#define C(x) do{checks++;if(!(x)){fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x);exit(1);}}while(0)
struct buf {uint8_t b[4096];size_t n;};
static void byte(struct buf *b,unsigned v){if(b->n==sizeof(b->b))abort();b->b[b->n++]=(uint8_t)v;}
static void raw(struct buf *b,uint64_t v,unsigned n){for(unsigned i=0;i<n;i++)byte(b,(unsigned)(v>>(8*i)));}
static void vi(struct buf *b,uint64_t v){do{unsigned c=v&127;v>>=7;byte(b,c|(v?128:0));}while(v);}
static void scalar(struct buf *b,unsigned id,unsigned wire,uint64_t v){vi(b,id*8+wire);if(!wire)vi(b,v);else raw(b,v,wire==1?8:4);}
static void blob(struct buf *b,unsigned id,const void *data,size_t n){const uint8_t *p=data;vi(b,id*8+2);vi(b,n);for(size_t i=0;i<n;i++)byte(b,p[i]);}
static void sub(struct buf *b,unsigned id,const struct buf *in){blob(b,id,in->b,in->n);}
static unsigned contains(const void *data,size_t n,const char *s){const uint8_t *p=data;size_t k=strlen(s);for(size_t i=0;i+k<=n;i++)if(!memcmp(p+i,s,k))return 1;return 0;}
static struct gms_probe p;
static const ssc_suid mock_uid[2]={{0x1122,0x3344},{0x5566,0x7788}};
static int send_(void *unused,uint32_t kind,uint32_t from,uint32_t node,uint32_t port,const void *b,uint32_t n){
 (void)unused;C(from>=GMS_PORT_BASE&&from<GMS_PORT_BASE+4&&node==9);C(b&&n);sends++;
 unsigned k=from-GMS_PORT_BASE;
 if(kind==6){C(port==0xfffffffeu);closes[k]++;return fail_close==from?5:0;}
 C(kind==1&&port==61);C(!contains(b,n,"accel"));
 if(!(k&1)){queries[k/2]++;C(contains(b,n,gms_types[k/2]));
  uint8_t want[116];size_t z=0;C(!ssc_encode_lookup(gms_types[k/2],strlen(gms_types[k/2]),1,0,want,sizeof(want),&z));
  C(n==z+7&&!memcmp((const uint8_t*)b+7,want,z));}
 return 0;
}
static void end_(void *unused,const struct gms_slot *s){(void)unused;C(s->index<2);ends++;}
static const struct gms_io io={NULL,send_,NULL,NULL,end_};
static struct buf ack(unsigned tx,uint64_t client){
 struct buf q={0};byte(&q,2);raw(&q,tx,2);raw(&q,SSC_REQUEST,2);raw(&q,25,2);
 byte(&q,2);raw(&q,4,2);raw(&q,0,4);byte(&q,16);raw(&q,8,2);raw(&q,client,8);byte(&q,17);raw(&q,4,2);raw(&q,0,4);return q;
}
static struct buf report(ssc_suid uid,unsigned id,uint64_t ticks,const struct buf *payload,uint64_t client){
 struct buf u={0},e={0},pb={0},q={0};
 scalar(&u,1,1,uid.low);scalar(&u,2,1,uid.high);sub(&pb,1,&u);
 scalar(&e,1,5,id);scalar(&e,2,1,ticks);sub(&e,3,payload);sub(&pb,2,&e);
 byte(&q,4);raw(&q,0,2);raw(&q,SSC_JUMBO_REPORT,2);raw(&q,pb.n+16,2);
 byte(&q,1);raw(&q,8,2);raw(&q,client,8);byte(&q,2);raw(&q,pb.n+2,2);raw(&q,pb.n,2);
 for(size_t i=0;i<pb.n;i++)byte(&q,pb.b[i]);return q;
}
static struct buf lookup(unsigned i,const char *type,unsigned count,uint64_t client){
 struct buf d={0};blob(&d,1,type,strlen(type));
 for(unsigned j=0;j<count;j++){struct buf u={0};scalar(&u,1,1,mock_uid[i].low+j);scalar(&u,2,1,mock_uid[i].high+j);sub(&d,2,&u);}
 return report((ssc_suid){SSC_LOOKUP_UID,SSC_LOOKUP_UID},SSC_SUID_EVENT,1,&d,client);
}
static struct buf attributes(const char *type,unsigned available,unsigned physical,uint32_t rate){
 struct buf a={0};
 for(unsigned id=0;id<=21;id++){
  if(id!=0&&id!=1&&id!=2&&id!=3&&id!=6&&id!=16&&id!=21)continue;
  struct buf attr={0},values={0},d={0};scalar(&attr,1,0,id);
  if(id<=2){const char *s=id==0?"HOST-MOCK":id==1?"TEST-NOT-HARDWARE":type;blob(&d,2,s,strlen(s));}
  if(id==3||id==21)scalar(&d,5,0,id==21?physical:available);
  if(id==16)scalar(&d,4,1,0);
  if(id==6){scalar(&d,3,5,0x43fa0000);sub(&values,1,&d);d.n=0;scalar(&d,3,5,rate);}
  sub(&values,1,&d);sub(&attr,2,&values);sub(&a,1,&attr);
 }return a;
}
static struct buf sample(uint32_t x){
 struct buf b={0},d={0};raw(&d,x,4);raw(&d,0xc0000000,4);raw(&d,0x411ccccd,4);sub(&b,1,&d);scalar(&b,2,0,3);return b;
}
static void rx(unsigned channel,struct buf q,uint64_t ms){C(gms_receive(&p,9,61,1,GMS_PORT_BASE+channel,q.b,q.n,ms));}
static void start(void){
 sends=ends=fail_close=0;memset(queries,0,sizeof(queries));memset(closes,0,sizeof(closes));
 gms_begin(&p,&io,1,1,100);gms_service(&p,1,400,1,0,9,61);gms_tick(&p,101);
 C(queries[0]==1&&queries[1]==1);
}
static void discover(unsigned i,unsigned count,uint64_t ms){rx(2*i,ack(1,10+i),ms);rx(2*i,lookup(i,gms_types[i],count,10+i),ms+1);}
static void config(unsigned i,const char *type,unsigned physical,uint32_t rate,uint64_t ms){
 struct buf a=attributes(type,1,physical,rate);struct ssa_probe *s=&p.slot[i].sample;
 C(s->phase==SSA_ATTR);rx(2*i+1,report(mock_uid[i],SSA_ATTR_EVENT,1,&a,20+i),ms);
 rx(2*i+1,ack(s->transaction,20+i),ms+1);gms_tick(&p,ms+2);
}
static void stream(unsigned i,uint64_t ms){struct ssa_probe *s=&p.slot[i].sample;rx(2*i+1,ack(s->transaction,20+i),ms);gms_tick(&p,ms+1);C(s->phase==SSA_STREAM);}
static void close_sample(unsigned i,uint64_t ms){struct ssa_probe *s=&p.slot[i].sample;C(s->phase==SSA_DISABLING);rx(2*i+1,ack(s->transaction,20+i),ms);gms_tick(&p,ms+1);C(s->phase==SSA_DONE&&s->disable_ack&&!s->live&&s->closes==1);}
int main(void){
 /* Strict type/physical/rate policy; no invented 100Hz or 1..400Hz cap. */
 struct ssa_attrs a;struct buf b=attributes("gyro",1,1,0x3f000000);
 C(!ssa_attrs_decode(b.b,b.n,&a));C(ssa_pick_rate_typed(&a,"gyro")==0x3f000000);
 C(!ssa_pick_rate_typed(&a,"mag")&&!ssa_pick_rate(&a));a.physical=0;C(!ssa_pick_rate_typed(&a,"gyro"));a.physical=1;
 uint32_t invalid[]={0,0x80000000,0x7f800000,0xff800000,0x7fc00000,0xbf800000};
 uint8_t req[80],old[80];size_t n,z;
 for(unsigned i=0;i<sizeof(invalid)/sizeof(invalid[0]);i++){
  a.nrates=1;a.rate[0]=invalid[i];C(!ssa_pick_rate_typed(&a,"gyro"));
  C(ssa_request_typed(mock_uid[0],SSA_CONFIG,invalid[i],req,sizeof(req),&n)<0&&n==0);
 }
 a.nrates=2;a.rate[0]=0x43fa0000;a.rate[1]=0x44480000;C(ssa_pick_rate_typed(&a,"gyro")==0x43fa0000); /* 500,800 =>500 */
 C(!ssa_request_typed(mock_uid[0],SSA_CONFIG,0x43fa0000,req,sizeof(req),&n));
 C(ssa_request(mock_uid[0],SSA_CONFIG,0x43fa0000,old,sizeof(old),&z)<0); /* old accel contract */
 C(!ssa_request_typed(mock_uid[0],SSA_CONFIG,0x42480000,req,sizeof(req),&n));
 C(!ssa_request(mock_uid[0],SSA_CONFIG,0x42480000,old,sizeof(old),&z)&&n==z&&!memcmp(req,old,n));
 gms_begin(&p,&io,0,1,100);gms_service(&p,1,400,1,0,9,61);gms_tick(&p,99999);C(!sends&&!p.enabled);
 start();discover(0,0,102);discover(1,0,104);gms_tick(&p,1000);C(sends==2&&!closes[0]&&!closes[2]);
 /* Late gyro discovery is actionable without closing an empty mag query. */
 rx(0,lookup(0,"mag",1,10),1001);C(p.slot[0].lookup.ignored==1);
 rx(0,lookup(0,"gyro",1,10),9000);gms_tick(&p,9001);
 C(closes[0]==1&&!p.slot[0].lookup.port_live&&p.slot[0].sample.phase==SSA_ATTR);
 C(p.slot[1].lookup.phase==ZSSC_WAIT&&!p.slot[1].attempted);
 rx(2,lookup(1,"mag",1,11),9002);gms_tick(&p,9003);C(p.slot[1].sample.phase==SSA_ATTR);
 config(0,"gyro",1,0x42480000,9004);config(1,"mag",1,0x41200000,9007);
 C(p.slot[0].sample.rate==0x42480000&&p.slot[1].sample.rate==0x41200000);
 b=sample(0x3f800000);rx(1,report(mock_uid[0],SSA_SAMPLE_EVENT,100,&b,20),9010);C(p.slot[0].sample.pre_ack==1&&!p.slot[0].sample.samples);
 stream(0,9011);stream(1,9013);
 rx(1,report(mock_uid[1],SSA_SAMPLE_EVENT,100,&b,20),9015);C(!p.slot[0].sample.samples&&p.slot[0].sample.ignored==1);
 for(unsigned j=0;j<8;j++)for(unsigned i=0;i<2;i++)rx(2*i+1,report(mock_uid[i],SSA_SAMPLE_EVENT,1000+j,&b,20+i),9020+j);
 gms_tick(&p,9030);close_sample(0,9031);close_sample(1,9033);
 C(p.done&&ends==2);for(unsigned i=0;i<2;i++)C(p.slot[i].sample.samples==8&&p.slot[i].sample.reliable==8&&!p.slot[i].sample.bad_samples);
 unsigned sent=sends;gms_tick(&p,99999);gms_stop(&p,"already-done");C(sends==sent&&ends==2);
 /* Empty gyro cannot starve mag. Empty is not absence; actual mag may pass. */
 start();discover(0,0,102);discover(1,1,104);gms_tick(&p,106);config(1,"mag",1,0x41200000,107);stream(1,110);
 gms_tick(&p,3111);close_sample(1,3112);C(!p.slot[1].sample.samples&&!strcmp(p.slot[1].sample.reason,"no-sample"));
 gms_tick(&p,20100);C(p.done&&p.slot[0].lookup.result[0].outcome==ZSSC_EMPTY_LIST&&closes[0]==1&&!p.slot[0].sample.config_sent);
 /* Wrong type and non-physical attributes never configure. */
 start();discover(0,1,102);discover(1,1,104);gms_tick(&p,106);
 config(0,"accel",1,0x42480000,107);config(1,"mag",0,0x41200000,110);
 C(p.done&&!p.slot[0].sample.config_sent&&!p.slot[1].sample.config_sent);
 /* Ambiguous UID and unsuccessful DEL_CLIENT stay explicit, no selection. */
 start();discover(0,2,102);discover(1,1,104);fail_close=GMS_PORT_BASE+2;gms_tick(&p,106);
 C(p.done&&!p.slot[0].sample.tx&&!p.slot[1].sample.tx&&p.slot[1].lookup.port_live);
 C(!strcmp(p.slot[0].reason,"ambiguous-suid-list-not-selected"));
 /* Peer gone between observed UID and first attributes cannot launch a probe. */
 start();discover(0,1,102);discover(1,1,104);gms_service(&p,0,400,1,0,9,61);gms_tick(&p,106);
 C(p.done&&!p.slot[0].sample.tx&&!p.slot[1].sample.tx);
 /* Real duplicate timestamp or nonfinite event is a failure, not replay. */
 start();discover(0,1,102);discover(1,1,104);gms_tick(&p,106);config(0,"gyro",1,0x42480000,107);config(1,"mag",1,0x41200000,110);
 stream(0,113);stream(1,115);rx(1,report(mock_uid[0],SSA_SAMPLE_EVENT,900,&b,20),117);
 rx(1,report(mock_uid[0],SSA_SAMPLE_EVENT,900,&b,20),118);C(p.slot[0].sample.bad_samples==1);
 b=sample(0x7f800000);rx(3,report(mock_uid[1],SSA_SAMPLE_EVENT,900,&b,21),119);C(p.slot[1].sample.bad_samples==1);
 sent=sends;gms_stop(&p,"HOST-stop");C(sends==sent&&p.done&&p.slot[0].sample.live&&p.slot[1].sample.live);
 printf("PASS %u bounded HOST checks; mock wire only, no native gyro/mag/HID result\n",checks);return 0;
}
