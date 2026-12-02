#include "ssa_probe.h"
#include <string.h>
static uint16_t le16(const uint8_t *p){return (uint16_t)(p[0]|(uint16_t)p[1]<<8);}
static void put(uint8_t *p,uint32_t v,unsigned n){for(unsigned i=0;i<n;i++)p[i]=(uint8_t)(v>>(8*i));}
static void emit(struct ssa_probe *p,const char *name){if(p->io.log)p->io.log(p->io.cookie,name,p);}
static void phase(struct ssa_probe *p,enum ssa_phase ph){p->phase=ph;p->sent=p->ack=0;}
static void finish(struct ssa_probe *p,const char *why){p->reason=why;phase(p,p->config_sent&&p->phase!=SSA_DISABLING?SSA_DISABLING:SSA_CLOSE);}
static int begin(struct ssa_probe *p,const struct ssa_io *io,unsigned enabled,uint32_t local,uint32_t node,uint32_t port,
                 ssc_suid uid,uint64_t ms,const char *type,uint32_t local_port){
 if(!p)return SSC_INVALID;memset(p,0,sizeof(*p));if(!enabled)return 0;
 if(!io||!io->send||!local||local>=0xfffffffeu||!node||node>=0xfffffffeu||node==local||!port||port>=0xfffffffeu||
 (!uid.low&&!uid.high)||(uid.low==SSC_LOOKUP_UID&&uid.high==SSC_LOOKUP_UID))return SSC_INVALID;
 p->local_port=local_port;p->expected_type=type;p->max_samples=SSA_SAMPLES;p->stream_limit_ms=SSA_STREAM_MS;p->work_limit_ms=SSA_WORK_MS;
 p->io=*io;p->local=local;p->node=node;p->port=port;p->uid=uid;p->began=p->last=ms;p->reason="running";
 phase(p,SSA_ATTR);emit(p,"BEGIN");return 0;
}
int ssa_begin(struct ssa_probe *p,const struct ssa_io *io,unsigned enabled,uint32_t local,uint32_t node,uint32_t port,ssc_suid uid,uint64_t ms){
 return begin(p,io,enabled,local,node,port,uid,ms,NULL,SSA_PORT);
}
int ssa_begin_typed(struct ssa_probe *p,const struct ssa_io *io,unsigned enabled,uint32_t local,uint32_t node,uint32_t port,
                    ssc_suid uid,uint64_t ms,const char *type,uint32_t local_port){
 if(!p)return SSC_INVALID;
 if(!enabled){memset(p,0,sizeof(*p));return 0;}
 if(!type||(strcmp(type,"accel")&&strcmp(type,"gyro")&&strcmp(type,"mag"))||!local_port||local_port>=0xfffffffeu){memset(p,0,sizeof(*p));return SSC_INVALID;}
 return begin(p,io,enabled,local,node,port,uid,ms,type,local_port);
}
void ssa_finish(struct ssa_probe *p,const char *why){
 if(p&&p->phase!=SSA_OFF&&p->phase!=SSA_DONE&&p->phase<SSA_DISABLING)finish(p,why);
}
int ssa_enable_continuous(struct ssa_probe *p,unsigned admitted_system_profile){
 /* No automatic activation, no global timeout weakening. Admission/SCM/map
  * coexistence is a separate MAIN-reviewed integration, NOT proven here. */
 if(!p||admitted_system_profile!=1||p->phase!=SSA_ATTR||p->tx)return SSC_INVALID;
 p->continuous=1;return 0;
}
void ssa_abort(struct ssa_probe *p,const char *why){
 if(!p||p->phase==SSA_OFF||p->phase==SSA_DONE)return;p->reason=why;p->phase=SSA_DONE;emit(p,"ABORT");
 /* live retained if no DEL_CLIENT; DSP stop still owns final teardown. */
}
void ssa_tick(struct ssa_probe *p,uint64_t ms){
 if(!p||p->phase==SSA_OFF||p->phase==SSA_DONE)return;
 if(ms<p->last){finish(p,"clock-backward");}else p->last=ms;
 if(!p->continuous&&p->phase<SSA_DISABLING&&ms>=p->began&&ms-p->began>=p->work_limit_ms)finish(p,"total-budget");
 if(p->phase==SSA_ATTR&&p->ack&&p->have_attrs){
  p->rate=p->expected_type?ssa_pick_rate_typed(&p->attrs,p->expected_type):ssa_pick_rate(&p->attrs);
  if(!p->rate)finish(p,p->expected_type?"no-matching-physical-advertised-stream-rate":"no-advertised-accel-stream-rate-1..400Hz");else phase(p,SSA_STREAM_CONFIG);
 }
 if(p->phase==SSA_STREAM_CONFIG&&p->ack){phase(p,SSA_STREAM);p->stream_ms=ms;emit(p,"STREAM");}
 if(!p->continuous&&p->phase==SSA_STREAM&&(p->samples>=p->max_samples||ms-p->stream_ms>=p->stream_limit_ms))finish(p,p->samples?"sample-window-complete":"no-sample");
 if(p->phase==SSA_DISABLING&&p->ack){p->disable_ack=1;phase(p,SSA_CLOSE);}
 if(p->sent&&!p->ack&&ms>=p->request_ms&&ms-p->request_ms>=1500)finish(p,"request-ack-timeout");
 if(p->phase==SSA_ATTR&&p->ack&&!p->have_attrs&&ms-p->request_ms>=3000)finish(p,"attribute-event-timeout");
 if(p->phase==SSA_CLOSE){
  if(p->live){uint8_t gone[20]={0};put(gone,6,4);put(gone+4,p->local,4);put(gone+8,p->local_port,4);
   p->closes++;p->close_rc=p->io.send(p->io.cookie,6,p->local_port,p->node,0xfffffffeu,gone,sizeof(gone));
   if(!p->close_rc)p->live=0;}
  p->phase=SSA_DONE;emit(p,"END");return;
 }
 if((p->phase==SSA_ATTR||p->phase==SSA_STREAM_CONFIG||p->phase==SSA_DISABLING)&&!p->sent){
  uint8_t packet[80];size_t n=0;uint32_t msg=p->phase==SSA_ATTR?SSA_ATTR_REQ:p->phase==SSA_STREAM_CONFIG?SSA_CONFIG:SSA_DISABLE;
  int rc=p->expected_type?ssa_request_typed(p->uid,msg,p->rate,packet+7,sizeof(packet)-7,&n):ssa_request(p->uid,msg,p->rate,packet+7,sizeof(packet)-7,&n);
  if(rc){finish(p,"encode-error");return;}
  packet[0]=0;put(packet+1,++p->transaction,2);put(packet+3,SSC_REQUEST,2);put(packet+5,(uint32_t)n,2);
  p->request_ms=ms;p->sent=1;p->live=1;p->tx++;if(msg==SSA_CONFIG)p->config_sent=1;
  p->send_rc=p->io.send(p->io.cookie,1,p->local_port,p->node,p->port,packet,(uint32_t)n+7);
  emit(p,msg==SSA_ATTR_REQ?"ATTR_TX":msg==SSA_CONFIG?"CONFIG_TX":"DISABLE_TX");
  if(p->send_rc)finish(p,"send-error");
 }
}
void ssa_receive(struct ssa_probe *p,uint32_t node,uint32_t port,uint32_t to_node,uint32_t to_port,const uint8_t *b,size_t n,uint64_t ms){
 if(!p||p->phase==SSA_OFF||p->phase==SSA_DONE)return;
 if(node!=p->node||port!=p->port||to_node!=p->local||to_port!=p->local_port){p->ignored++;return;}
 if(ms<p->last){finish(p,"clock-backward");return;}p->last=ms;
 if(!b||n<7||n-7>SSC_MAX_BODY||le16(b+5)!=n-7){finish(p,"bad-qmi-envelope");return;}
 uint16_t msg=le16(b+3);p->rx++;
 if(b[0]==2){
  if(!p->sent||p->ack||msg!=SSC_REQUEST||le16(b+1)!=p->transaction){p->ignored++;return;}
  ssc_response a;
  if(ssc_decode_response(msg,b+7,n-7,&a)){finish(p,"malformed-ack");return;}
  if(a.result||a.error||!a.has_client_id||(a.has_sns_result&&a.sns_result)){p->remote_error=a.error?a.error:a.sns_result;finish(p,"qmi-or-sns-error");return;}
  if((p->have_client&&p->client!=a.client_id)||(p->have_event_client&&p->event_client!=a.client_id)){finish(p,"wrong-client");return;}
  p->have_client=1;p->client=a.client_id;p->ack=1;emit(p,"ACK");return;
 }
 if(b[0]!=4||(msg!=SSC_REPORT&&msg!=SSC_JUMBO_REPORT)){p->ignored++;return;}
 struct ssa_report r;
 if(ssa_report_decode(msg,b+7,n-7,&r)){finish(p,"malformed-report");return;}
 if(r.source.low!=p->uid.low||r.source.high!=p->uid.high){p->ignored++;return;}
 if((p->have_client&&p->client!=r.client)||(p->have_event_client&&p->event_client!=r.client)){finish(p,"wrong-client");return;}
 p->event_client=r.client;p->have_event_client=1;
 for(unsigned i=0;i<r.count;i++){
  const struct ssa_event *e=&r.event[i];
  if(e->message_id==SSA_ATTR_EVENT&&p->phase==SSA_ATTR){
   if(ssa_attrs_decode(e->payload,e->bytes,&p->attrs)){finish(p,"malformed-attributes");return;}
   p->have_attrs=1;emit(p,"ATTR");
  }else if(e->message_id==SSA_ERROR_EVENT){
   if(ssa_error_decode(e->payload,e->bytes,&p->remote_error))finish(p,"malformed-error-event");
   else finish(p,"sensor-error-event");emit(p,"ERROR");return;
  }else if(e->message_id==ZSP_CAL_EVENT){
   /* UID/client/envelope already validated above. Store true coefficients,
    * NEVER apply physical factory calibration a second time to sample data. */
   struct zsp_cal3 cal;
   p->calibration_ticks=e->timestamp;p->calibration_wire_events++;
   p->calibration_wire_bytes=(uint32_t)e->bytes;p->calibration_wire_stored=(uint32_t)(e->bytes<sizeof(p->calibration_wire)?e->bytes:sizeof(p->calibration_wire));
   memcpy(p->calibration_wire,e->payload,p->calibration_wire_stored);
   if(zsp_cal3_decode(e->payload,e->bytes,&cal)) {p->calibration_bad++;emit(p,"CAL_BAD");}
   else {p->calibration=cal;p->calibration_count++;
    p->calibration_origin=zsp_cal_origin(&p->attrs);emit(p,"CAL");}
  }else if(e->message_id==SSA_SAMPLE_EVENT&&(p->phase==SSA_STREAM||p->phase==SSA_STREAM_CONFIG)){
   if(!p->ack&&p->phase==SSA_STREAM_CONFIG){p->pre_ack++;continue;}
   struct ssa_sample sample;
   if(ssa_sample_decode(e->payload,e->bytes,e->timestamp,&sample)||!sample.timestamp||
      (p->samples&&sample.timestamp<=p->latest.timestamp)){p->bad_samples++;finish(p,"invalid-sample-or-timestamp");return;}
   if(p->samples==UINT32_MAX){finish(p,"sample-counter-limit");return;}
   if(!p->continuous&&p->samples==p->max_samples)continue;
   p->latest=sample;p->samples++;p->reliable+=sample.status!=0;emit(p,"SAMPLE");
   if(p->io.sample)p->io.sample(p->io.cookie,&sample);
  }else {p->unknown_events++;p->unknown_id=e->message_id;if(p->unknown_events<=4)emit(p,"OTHER_EVENT");}
 }
}
