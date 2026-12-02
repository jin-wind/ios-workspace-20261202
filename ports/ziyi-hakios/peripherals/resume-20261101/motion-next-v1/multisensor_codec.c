/* Build as replacement codec TU (not alongside ssa_codec.o) to reuse the exact
 * qualified QMI/PB/attribute parser. No changes to that frozen source.
 * New typed events from pinned Qualcomm sns_gyro/mag/ambient_light/proximity. */
#include "../sample-v2/ssa_codec.c"
#include "multisensor_codec.h"
const char *const zsm_types[ZSM_KINDS]={"accel","gyro","mag","ambient_light","proximity"};
int zsm_choose(enum zsm_kind kind,const struct ssa_attrs *a,struct zsm_config *out){
 const uint32_t need=(1u<<2)|(1u<<3)|(1u<<16);struct zsm_config c={0};
 if((unsigned)kind>=ZSM_KINDS||!a||!out||(a->seen&need)!=need||!a->available||strcmp(a->type,zsm_types[kind]))return SSC_INVALID;
 if(a->stream_type==1&&(kind==ZSM_AMBIENT_LIGHT||kind==ZSM_PROXIMITY))c.message=514;
 else if(a->stream_type==0){
  if(!(a->seen&(1u<<6))||a->nrates>SSA_RATES)return SSC_INVALID;
  for(unsigned i=0;i<a->nrates;i++)if(a->rate[i]>=0x3f800000u&&a->rate[i]<=0x43c80000u&&(!c.rate_bits||a->rate[i]<c.rate_bits))c.rate_bits=a->rate[i];
  if(!c.rate_bits)return SSC_UNSUPPORTED;c.message=513;
 }else return SSC_UNSUPPORTED;
 *out=c;return 0;
}
int zsm_request(ssc_suid u,struct zsm_config c,uint8_t *out,size_t cap,size_t *n){
 if(c.message==513)return ssa_request(u,SSA_CONFIG,c.rate_bits,out,cap,n);
 if(c.message!=514||c.rate_bits){if(n)*n=0;return SSC_INVALID;}
 /* Same empty-body envelope as the qualified attr request; change only the
  * fixed32 msg_id. Assert the fixed pinned encoder tag/size, not arbitrary data. */
 int rc=ssa_request(u,SSA_ATTR_REQ,0,out,cap,n);if(rc)return rc;
 if(*n!=42||out[25]!=0x15){*n=0;return SSC_INVALID;}put(out+26,514,4);return 0;
}
int zsm_decode(enum zsm_kind kind,uint32_t msg,const uint8_t *p,size_t n,uint64_t ts,struct zsm_value *out){
 if((unsigned)kind>=ZSM_KINDS||!p||!out||!ts||n>10240)return SSC_INVALID;
 struct zsm_value v={.ticks=ts};span s={p,n};field f;unsigned seen=0;
 if(kind==ZSM_PROXIMITY){
  if(msg!=769&&msg!=1031)return SSC_UNSUPPORTED;
  while(s.n){if(next(&s,&f))return SSC_INVALID;if(f.id<1||f.id>3)continue;
   if(one(&seen,1u<<(f.id-1),0,f)||f.v>UINT32_MAX)return SSC_INVALID;
   if(f.id==1){if(f.v>1)return SSC_INVALID;v.near=(uint32_t)f.v;}
   if(f.id==2)v.raw_adc=(uint32_t)f.v;
   if(f.id==3){if(f.v>3)return SSC_INVALID;v.status=(uint32_t)f.v;}}
  if(seen!=7)return SSC_INVALID; /* never synthesize FAR or status when missing */
 }else{
  if(msg!=1025)return SSC_UNSUPPORTED;unsigned want=kind==ZSM_AMBIENT_LIGHT?2:3;
  while(s.n){if(next(&s,&f))return SSC_INVALID;
   if(f.id==1){if((f.wire!=5&&f.wire!=2)||f.b.n%4)return SSC_INVALID;
    span d=f.b;while(d.n){if(v.count==want)return SSC_LIMIT;uint32_t b=(uint32_t)le(d.p,4);
     if((b&0x7f800000u)==0x7f800000u)return SSC_INVALID;v.bits[v.count++]=b;d.p+=4;d.n-=4;}}
   if(f.id==2){if(one(&seen,1,0,f)||f.v>3)return SSC_INVALID;v.status=(uint32_t)f.v;}}
  if(v.count!=want||seen!=1)return SSC_INVALID;
 }
 *out=v;return 0;
}
