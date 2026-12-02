/* Same native-qualified named lookup + SSA wire, three real streams. Starts
 * ONLY after exclusive cdev claim under the original START/STOP mutex. */
#include "lm3_probe.h"
#include <string.h>
const char *const lm3_types[LM3_COUNT]={"accel","gyro","mag"};
static int send_(void *v,uint32_t kind,uint32_t from,uint32_t node,uint32_t port,const void *b,uint32_t n){
 struct lm3_slot *s=v;return s->owner->io.send(s->owner->io.cookie,kind,from,node,port,b,n);
}
static void lookup_log(void *v,const char *event,unsigned index,const struct zssc_result *r){
 struct lm3_slot *s=v;(void)index;
 if(s->owner->io.lookup_log)s->owner->io.lookup_log(s->owner->io.cookie,s,event,r);
}
static void sample_log(void *v,const char *event,const struct ssa_probe *p){
 struct lm3_slot *s=v;if(s->owner->io.sample_log)s->owner->io.sample_log(s->owner->io.cookie,s,event,p);
}
static void report_end(struct lm3_probe *p){
 unsigned ended=0;
 for(unsigned i=0;i<LM3_COUNT;i++){
  struct lm3_slot *s=&p->slot[i];
  if(!s->attempted||(s->sample.phase!=SSA_OFF&&s->sample.phase!=SSA_DONE))continue;
  ended++;
  if(!s->reported){s->reported=1;if(p->io.channel_end)p->io.channel_end(p->io.cookie,s);}
 }
 if(ended==LM3_COUNT&&!p->done){p->done=1;if(p->io.all_end)p->io.all_end(p->io.cookie,p);}
}
int lm3_begin(struct lm3_probe *p,const struct lm3_io *io,uint32_t generation,uint32_t local,uint64_t ms){
 memset(p,0,sizeof(*p));
 if(!io||!io->send||!generation||generation>LM3_GENERATIONS||!local||local>=ZSSC_QRTR_CONTROL)return SSC_INVALID;
 p->io=*io;p->enabled=1;p->generation=generation;
 for(unsigned i=0;i<LM3_COUNT;i++){
  struct lm3_slot *s=&p->slot[i];s->owner=p;s->index=i;s->reason="lookup";
  const struct zssc_io q={s,send_,lookup_log};
  s->begin_rc=zssc_begin_named(&s->lookup,&q,1,local,ms,lm3_types[i],LM3_PORT_BASE+generation*8+2*i);
  if(s->begin_rc){s->attempted=1;s->reason="lookup-begin-refused";}
 }
 return 0;
}
void lm3_service(struct lm3_probe *p,unsigned arrived,uint32_t service,uint32_t version,uint32_t instance,uint32_t node,uint32_t port){
 if(!p->enabled)return;
 for(unsigned i=0;i<LM3_COUNT;i++){
  struct lm3_slot *s=&p->slot[i];
  if(!arrived&&service==SSC_SCHEMA_SERVICE&&version==SSC_SCHEMA_MAJOR&&!instance&&
     s->lookup.bound&&s->lookup.node==node&&s->lookup.peer_port==port){
   s->peer_gone=1;ssa_abort(&s->sample,"service-gone");
  }
  zssc_service(&s->lookup,arrived,service,version,instance,node,port);
 }
}
void lm3_bye(struct lm3_probe *p,uint32_t node){
 if(!p->enabled)return;
 for(unsigned i=0;i<LM3_COUNT;i++){
  struct lm3_slot *s=&p->slot[i];if(s->lookup.node!=node)continue;
  s->peer_gone=1;zssc_stop(&s->lookup,ZSSC_PEER_GONE);ssa_abort(&s->sample,"peer-bye");
 }
}
void lm3_tick(struct lm3_probe *p,uint64_t ms,unsigned want){
 if(!p->enabled||p->done)return;if(!want)p->stopping=1;
 for(unsigned i=0;i<LM3_COUNT;i++){
  struct lm3_slot *s=&p->slot[i];struct zssc_probe *q=&s->lookup;
  if(p->stopping){zssc_finish(q,ZSSC_CANCELLED);ssa_finish(&s->sample,"consumer-stop");}
  zssc_tick(q,ms);
  if(!s->attempted&&q->phase==ZSSC_DONE){
   const struct zssc_result *r=&q->result[0];s->attempted=1;
   if(p->stopping)s->reason="consumer-stop-before-attributes";
   else if(s->peer_gone)s->reason="peer-gone-before-attributes";
   else if(r->outcome!=ZSSC_OBSERVED)s->reason=zssc_outcome_name(r->outcome);
   else if(r->count!=1)s->reason="ambiguous-suid-not-selected";
   else if(!q->bound||q->port_live||r->close_rc||!q->close_attempts)s->reason="lookup-not-retired";
   else {
    const struct ssa_io io={s,send_,sample_log,NULL};
    s->begin_rc=ssa_begin_typed(&s->sample,&io,1,q->local_node,q->node,q->peer_port,r->suids[0],ms,lm3_types[i],q->port_base+1);
    s->reason=s->begin_rc?"sample-begin-refused":"continuous-live";
    if(!s->begin_rc){s->sample.max_samples=4096;s->sample.stream_limit_ms=60000;s->sample.work_limit_ms=65000;}
   }
  }
  ssa_tick(&s->sample,ms);
  if(s->sample.phase==SSA_DONE)s->reason=s->sample.reason;
 }
 report_end(p);
}
unsigned lm3_receive(struct lm3_probe *p,uint32_t node,uint32_t port,uint32_t to_node,uint32_t to_port,const uint8_t *b,size_t n,uint64_t ms){
 if(!p->enabled)return 0;
 uint32_t base=LM3_PORT_BASE+p->generation*8;
 if(to_port<base||to_port>=base+2*LM3_COUNT)return 0;
 unsigned i=(to_port-base)/2;struct lm3_slot *s=&p->slot[i];
 if((to_port-base)&1)ssa_receive(&s->sample,node,port,to_node,to_port,b,n,ms);
 else zssc_receive(&s->lookup,node,port,to_node,to_port,b,n,ms);
 return 1;
}
void lm3_abort(struct lm3_probe *p,const char *why){
 if(!p->enabled||p->done)return;
 for(unsigned i=0;i<LM3_COUNT;i++){
  struct lm3_slot *s=&p->slot[i];zssc_stop(&s->lookup,ZSSC_CANCELLED);ssa_abort(&s->sample,why);s->reason=why;s->attempted=1;
 }
 report_end(p);
}
