/* Two finite real sensor paths; no hardware defaults, fusion, HID or cdev.
 * Existing single-owner GLINK worker serializes every call. Registry continues
 * serving through the entire test, until the unchanged ADSP worker stop. */
#include "gms_probe.h"
#include <string.h>
const char *const gms_types[GMS_KINDS]={"gyro","mag"};
static int send_(void *v,uint32_t kind,uint32_t from,uint32_t node,uint32_t port,const void *b,uint32_t n){
 struct gms_slot *s=v;return s->owner->io.send(s->owner->io.cookie,kind,from,node,port,b,n);
}
static void lookup_log(void *v,const char *event,unsigned index,const struct zssc_result *r){
 struct gms_slot *s=v;(void)index;
 if(s->owner->io.lookup_log)s->owner->io.lookup_log(s->owner->io.cookie,s,event,r);
}
static void sample_log(void *v,const char *event,const struct ssa_probe *p){
 struct gms_slot *s=v;
 if(s->owner->io.sample_log)s->owner->io.sample_log(s->owner->io.cookie,s,event,p);
}
static void end_log(struct gms_probe *p){
 for(unsigned i=0;i<GMS_KINDS;i++)if(p->io.end_log)p->io.end_log(p->io.cookie,&p->slot[i]);
}
void gms_begin(struct gms_probe *p,const struct gms_io *io,unsigned enabled,uint32_t local,uint64_t ms){
 memset(p,0,sizeof(*p));if(!enabled||!io||!io->send)return;p->io=*io;p->enabled=1;
 for(unsigned i=0;i<GMS_KINDS;i++){
  struct gms_slot *s=&p->slot[i];s->owner=p;s->index=i;s->reason="lookup";
  const struct zssc_io q={s,send_,lookup_log};
  s->begin_rc=zssc_begin_named(&s->lookup,&q,1,local,ms,gms_types[i],GMS_PORT_BASE+2*i);
  if(s->begin_rc){s->attempted=1;s->reason="lookup-begin-refused";}
 }
}
void gms_service(struct gms_probe *p,unsigned arrived,uint32_t service,uint32_t version,uint32_t instance,uint32_t node,uint32_t port){
 if(!p->enabled)return;
 for(unsigned i=0;i<GMS_KINDS;i++){
  struct gms_slot *s=&p->slot[i];
  if(!arrived&&service==SSC_SCHEMA_SERVICE&&version==SSC_SCHEMA_MAJOR&&!instance&&
     s->lookup.bound&&s->lookup.node==node&&s->lookup.peer_port==port){
   s->peer_gone=1;ssa_abort(&s->sample,"service-gone");
  }
  zssc_service(&s->lookup,arrived,service,version,instance,node,port);
 }
}
void gms_bye(struct gms_probe *p,uint32_t node){
 if(!p->enabled)return;
 for(unsigned i=0;i<GMS_KINDS;i++){
  struct gms_slot *s=&p->slot[i];if(s->lookup.node!=node)continue;
  s->peer_gone=1;zssc_stop(&s->lookup,ZSSC_PEER_GONE);ssa_abort(&s->sample,"peer-bye");
 }
}
void gms_tick(struct gms_probe *p,uint64_t ms){
 if(!p->enabled||p->done)return;unsigned finished=0;
 for(unsigned i=0;i<GMS_KINDS;i++){
  struct gms_slot *s=&p->slot[i];struct zssc_probe *q=&s->lookup;
  zssc_tick(q,ms);
  if(!s->attempted&&q->phase==ZSSC_DONE){
   const struct zssc_result *r=&q->result[0];s->attempted=1;
   if(s->peer_gone)s->reason="peer-gone-before-attributes";
   else if(r->outcome!=ZSSC_OBSERVED)s->reason=zssc_outcome_name(r->outcome);
   else if(r->count!=1)s->reason="ambiguous-suid-list-not-selected";
   else if(!q->bound||q->port_live||r->close_rc||!q->close_attempts)s->reason="lookup-not-retired";
   else {
    const struct ssa_io io={s,send_,sample_log,NULL};
    s->begin_rc=ssa_begin_typed(&s->sample,&io,1,q->local_node,q->node,q->peer_port,r->suids[0],ms,
                                gms_types[i],GMS_PORT_BASE+2*i+1);
    s->reason=s->begin_rc?"sample-begin-refused":"sample-started";
   }
  }
  ssa_tick(&s->sample,ms);
  if(s->sample.phase==SSA_DONE)s->reason=s->sample.reason;
  finished+=s->attempted&&(s->sample.phase==SSA_OFF||s->sample.phase==SSA_DONE);
 }
 if(finished==GMS_KINDS){p->done=1;end_log(p);}
}
unsigned gms_receive(struct gms_probe *p,uint32_t node,uint32_t port,uint32_t to_node,uint32_t to_port,const uint8_t *b,size_t n,uint64_t ms){
 if(!p->enabled||to_port<GMS_PORT_BASE||to_port>=GMS_PORT_BASE+2*GMS_KINDS)return 0;
 unsigned i=(to_port-GMS_PORT_BASE)/2;struct gms_slot *s=&p->slot[i];
 if((to_port-GMS_PORT_BASE)&1)ssa_receive(&s->sample,node,port,to_node,to_port,b,n,ms);
 else zssc_receive(&s->lookup,node,port,to_node,to_port,b,n,ms);
 return 1;
}
void gms_stop(struct gms_probe *p,const char *why){
 if(!p->enabled||p->done)return;
 for(unsigned i=0;i<GMS_KINDS;i++){
  struct gms_slot *s=&p->slot[i];zssc_stop(&s->lookup,ZSSC_CANCELLED);ssa_abort(&s->sample,why);
  s->reason=why;
 }
 p->done=1;end_log(p);
}
