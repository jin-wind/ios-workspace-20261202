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
int main(void){
 start();struct buf attr=attributes(1,1);receive(&p,report(mock_uid,SSA_ATTR_EVENT,1,&attr,0),101);ack(&p,0,102);ssa_tick(&p,103);
 ack(&p,0,104);ssa_tick(&p,105);C(p.phase==SSA_STREAM);
 struct buf cal={0},data={0};raw(&data,0x3f800000,4);raw(&data,0xbf800000,4);raw(&data,0,4);sub(&cal,1,&data);scalar(&cal,4,0,3);scalar(&cal,5,5,123);
 receive(&p,report(mock_uid,ZSP_CAL_EVENT,500,&cal,0),106);
 C(p.calibration_count==1&&p.calibration_origin==ZSP_FACTORY_ALREADY_APPLIED&&p.calibration.status==3&&p.calibration.cal_id==123&&!p.samples);
 struct buf sample_data=sample(1,0x3f800000);receive(&p,report(mock_uid,SSA_SAMPLE_EVENT,1000,&sample_data,0),107);
 C(p.samples==1&&p.latest.xyz[0]==0x3f800000&&p.latest.xyz[1]==0xc0000000); /* no bias subtraction */
 receive(&p,report((ssc_suid){9,9},ZSP_CAL_EVENT,501,&cal,0),108);C(p.calibration_count==1&&p.ignored==1);
 struct buf wrong={0};scalar(&wrong,3,0,3);receive(&p,report(mock_uid,ZSP_CAL_EVENT,502,&wrong,0),109);
 C(p.calibration_bad==1&&p.calibration_count==1&&p.phase==SSA_STREAM&&p.samples==1);
 ssa_finish(&p,"HOST-explicit-stop");ssa_tick(&p,110);ack(&p,0,111);ssa_tick(&p,112);C(p.phase==SSA_DONE&&!p.live&&p.disable_ack);
 puts("PASS HOST actual receivehook: correlated1022 captured, wrongUID rejected, donor schema rejected, physical points unchanged, normal disable/close retained");return 0;
}
