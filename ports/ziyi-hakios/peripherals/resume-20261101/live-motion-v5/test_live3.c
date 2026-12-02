/* HOST wire fixtures ONLY. These UIDs/values never enter a phone image. */
#include "lm3_probe.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks,sends,ends,queries[3],closes[6],fail_close;
#define C(x) do{checks++;if(!(x)){fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x);exit(1);}}while(0)
struct buf {uint8_t b[4096];size_t n;};
static void byte(struct buf *b,unsigned v){if(b->n==sizeof(b->b))abort();b->b[b->n++]=(uint8_t)v;}
static void raw(struct buf *b,uint64_t v,unsigned n){for(unsigned i=0;i<n;i++)byte(b,(unsigned)(v>>(8*i)));}
static void vi(struct buf *b,uint64_t v){do{unsigned c=v&127;v>>=7;byte(b,c|(v?128:0));}while(v);}
static void scalar(struct buf *b,unsigned id,unsigned wire,uint64_t v){vi(b,id*8+wire);if(!wire)vi(b,v);else raw(b,v,wire==1?8:4);}
static void blob(struct buf *b,unsigned id,const void *data,size_t n){const uint8_t *p=data;vi(b,id*8+2);vi(b,n);for(size_t i=0;i<n;i++)byte(b,p[i]);}
static void sub(struct buf *b,unsigned id,const struct buf *in){blob(b,id,in->b,in->n);}
static unsigned contains(const void *data,size_t n,const char *s){const uint8_t *p=data;size_t k=strlen(s);for(size_t i=0;i+k<=n;i++)if(!memcmp(p+i,s,k))return 1;return 0;}
static struct lm3_probe p;
static unsigned want=1;
#define TICK(p,t) lm3_tick(p,t,want)
static const ssc_suid mock_uid[3]={{0x1122,0x3344},{0x5566,0x7788},{0x99aa,0xbbcc}};
static int send_(void *unused,uint32_t kind,uint32_t from,uint32_t node,uint32_t port,const void *b,uint32_t n){
 (void)unused;C(from>=(LM3_PORT_BASE+p.generation*8)&&from<(LM3_PORT_BASE+p.generation*8)+6&&node==9);C(b&&n);sends++;
 unsigned k=from-(LM3_PORT_BASE+p.generation*8);
 if(kind==6){C(port==0xfffffffeu);closes[k]++;return fail_close==from?5:0;}
 C(kind==1&&port==61);
 if(!(k&1)){queries[k/2]++;C(contains(b,n,lm3_types[k/2]));
  uint8_t want[116];size_t z=0;C(!ssc_encode_lookup(lm3_types[k/2],strlen(lm3_types[k/2]),1,0,want,sizeof(want),&z));
  C(n==z+7&&!memcmp((const uint8_t*)b+7,want,z));}
 return 0;
}
static void end_(void *unused,const struct lm3_slot *s){(void)unused;C(s->index<3);ends|=1u<<s->index;}
static unsigned aggregates;
static void all_end_(void *u,const struct lm3_probe *s){(void)u;C(s->done&&ends==7);aggregates++;}
static const struct lm3_io io={NULL,send_,NULL,NULL,end_,all_end_};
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
static void rx(unsigned channel,struct buf q,uint64_t ms){C(lm3_receive(&p,9,61,1,(LM3_PORT_BASE+p.generation*8)+channel,q.b,q.n,ms));}
static void start(void){
 sends=ends=fail_close=aggregates=0;memset(queries,0,sizeof(queries));memset(closes,0,sizeof(closes));
 C(!lm3_begin(&p,&io,1,1,100));lm3_service(&p,1,400,1,0,9,61);TICK(&p,101);
 C(queries[0]==1&&queries[1]==1&&queries[2]==1);
}
static void discover(unsigned i,unsigned count,uint64_t ms){rx(2*i,ack(1,10+i),ms);rx(2*i,lookup(i,lm3_types[i],count,10+i),ms+1);}
static void config(unsigned i,const char *type,unsigned physical,uint32_t rate,uint64_t ms){
 struct buf a=attributes(type,1,physical,rate);struct ssa_probe *s=&p.slot[i].sample;
 C(s->phase==SSA_ATTR);rx(2*i+1,report(mock_uid[i],SSA_ATTR_EVENT,1,&a,20+i),ms);
 rx(2*i+1,ack(s->transaction,20+i),ms+1);TICK(&p,ms+2);
}
static void stream(unsigned i,uint64_t ms){struct ssa_probe *s=&p.slot[i].sample;rx(2*i+1,ack(s->transaction,20+i),ms);TICK(&p,ms+1);C(s->phase==SSA_STREAM);}
static void close_sample(unsigned i,uint64_t ms){struct ssa_probe *s=&p.slot[i].sample;C(s->phase==SSA_DISABLING);rx(2*i+1,ack(s->transaction,20+i),ms);TICK(&p,ms+1);C(s->phase==SSA_DONE&&s->disable_ack&&!s->live&&s->closes==1);}
int main(void){
 C(lm3_begin(&p,&io,0,1,100)==SSC_INVALID);TICK(&p,200);C(!sends);
 start();for(unsigned i=0;i<3;i++)discover(i,1,102+i*2);TICK(&p,110);
 for(unsigned i=0;i<3;i++)config(i,lm3_types[i],1,i==2?0x41200000:0x42480000,111+i*3);
 for(unsigned i=0;i<3;i++)stream(i,121+i*2);
 struct buf b=sample(0x3f800000);
 for(unsigned j=0;j<20;j++)for(unsigned i=0;i<3;i++)rx(2*i+1,report(mock_uid[i],SSA_SAMPLE_EVENT,1000+j,&b,20+i),130+j);
 TICK(&p,10100);for(unsigned i=0;i<3;i++)C(p.slot[i].sample.phase==SSA_STREAM&&p.slot[i].sample.samples==20);
 C(!ends&&!aggregates&&!p.done); /* not old8 samples/3s/10s */
 ssa_finish(&p.slot[0].sample,"HOST-one-channel-stop");TICK(&p,10101);close_sample(0,10102);
 C(ends==1&&!aggregates&&!p.done); /* ONE channel cannot clear whole active claim */
 want=0;TICK(&p,10104);close_sample(1,10105);C(ends==3&&!aggregates&&!p.done);
 close_sample(2,10107);C(ends==7&&aggregates==1&&p.done);
 unsigned n=sends;TICK(&p,99999);lm3_abort(&p,"done");C(sends==n&&aggregates==1);
 /* Stop during discovery actually DEL_CLIENTs every live lookup. */
 want=1;start();want=0;TICK(&p,102);C(p.done&&ends==7&&aggregates==1);
 for(unsigned i=0;i<3;i++)C(closes[2*i]==1&&!p.slot[i].lookup.port_live&&!p.slot[i].sample.tx);
 /* No cached peer/no send: stopping retires without inventing a close. */
 sends=ends=aggregates=0;C(!lm3_begin(&p,&io,2,1,100));lm3_tick(&p,101,0);C(p.done&&!sends&&aggregates==1);
 /* Fresh generation gets different ports and old traffic cannot count. */
 want=1;sends=ends=aggregates=0;C(!lm3_begin(&p,&io,2,1,100));lm3_service(&p,1,400,1,0,9,61);TICK(&p,101);
 struct buf q=ack(1,10);C(!lm3_receive(&p,9,61,1,LM3_PORT_BASE+8,q.b,q.n,102));
 C(!p.slot[0].lookup.result[0].ack);lm3_tick(&p,103,0);C(p.done);
 /* A fatal path sends no new packets and keeps every unclosed live bit. */
 want=1;start();n=sends;lm3_abort(&p,"HOST-fatal");C(sends==n&&p.done&&aggregates==1);
 for(unsigned i=0;i<3;i++)C(p.slot[i].lookup.port_live);
 printf("PASS %u HOST continuous-three/independent-ports/aggregate-retire checks; fixtures not hardware\n",checks);return 0;
}
