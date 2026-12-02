/* Replacement codec TU, never linked alongside ssa_codec.o. Reuse the native
 * parser/encoder unchanged, add exact pinned sns_cal/device_orient contracts. */
#include "../live-motion-v5/ssa_codec.c"
#include "ssc_ext.h"
const char *const zsp_types[ZSP_KINDS]={"gyro_cal","mag_cal","device_orient"};
static int floats3(field f,uint32_t *v,uint32_t *n,uint32_t max){
 if((f.wire!=5&&f.wire!=2)||f.b.n%4)return SSC_INVALID;
 span d=f.b;while(d.n){if(*n==max)return SSC_LIMIT;uint32_t bits=(uint32_t)le(d.p,4);
  if((bits&0x7f800000u)==0x7f800000u)return SSC_INVALID;v[(*n)++]=bits;d.p+=4;d.n-=4;
 }return 0;
}
int zsp_cal3_decode(const uint8_t *p,size_t n,struct zsp_cal3 *out){
 if(!p||!out||n>10240)return SSC_INVALID;span s={p,n};field f;unsigned seen=0;struct zsp_cal3 v={0};
 while(s.n){if(next(&s,&f))return SSC_INVALID;int rc=0;
  if(f.id==1)rc=floats3(f,v.bias,&v.nbias,3);
  else if(f.id==2)rc=floats3(f,v.scale,&v.nscale,3);
  else if(f.id==3)rc=floats3(f,v.matrix,&v.nmatrix,9);
  else if(f.id==4){if(one(&seen,1,0,f)||f.v>3)return SSC_INVALID;v.status=(uint32_t)f.v;}
  else if(f.id==5){if(one(&seen,2,5,f))return SSC_INVALID;v.has_cal_id=1;v.cal_id=(uint32_t)f.v;}
  if(rc)return rc;
 }
 if(!(seen&1)||(v.nbias&&v.nbias!=3)||(v.nscale&&v.nscale!=3)||(v.nmatrix&&v.nmatrix!=9))return SSC_INVALID;
 *out=v;return 0;
}
enum zsp_origin zsp_cal_origin(const struct ssa_attrs *a){
 const uint32_t need=(1u<<2)|(1u<<3)|(1u<<16)|(1u<<21);
 if(!a||(a->seen&need)!=need||!a->available)return ZSP_UNKNOWN;
 if(a->physical&&!a->stream_type&&(!strcmp(a->type,"accel")||!strcmp(a->type,"gyro")||!strcmp(a->type,"mag")))return ZSP_FACTORY_ALREADY_APPLIED;
 if(!a->physical&&a->stream_type==1&&(!strcmp(a->type,"gyro_cal")||!strcmp(a->type,"mag_cal")))return ZSP_DYNAMIC_CORRECTION;
 return ZSP_UNKNOWN;
}
int zsp_orient_decode(const uint8_t *p,size_t n,int32_t *out){
 if(!p||!out||n>128)return SSC_INVALID;span s={p,n};field f;unsigned seen=0;int32_t state=-1;
 while(s.n){if(next(&s,&f))return SSC_INVALID;if(f.id!=1)continue;
  if(one(&seen,1,0,f))return SSC_INVALID;
  if(f.v<=3)state=(int32_t)f.v;else if(f.v==UINT64_MAX||f.v==UINT32_MAX)state=-1;else return SSC_INVALID;
 }
 if(seen!=1)return SSC_INVALID;*out=state;return 0;
}
unsigned zsp_orient_uidevice(int32_t state){
 /* SEE default,+X-up,-Y-up,-X-up -> Apple's home-button bottom/right/top/left. */
 static const unsigned map[]={1,3,2,4};return state>=0&&state<4?map[state]:0;
}
int zsp_lookup(enum zsp_kind kind,uint8_t *out,size_t cap,size_t *n){
 if((unsigned)kind>=ZSP_KINDS){if(n)*n=0;return SSC_INVALID;}
 return ssc_encode_lookup(zsp_types[kind],strlen(zsp_types[kind]),1,0,out,cap,n);
}
int zsp_onchange_request(enum zsp_kind kind,const struct ssa_attrs *a,ssc_suid uid,uint8_t *out,size_t cap,size_t *n){
 const uint32_t need=(1u<<2)|(1u<<3)|(1u<<16);
 if(n)*n=0;if((unsigned)kind>=ZSP_KINDS||!a||(a->seen&need)!=need||!a->available||a->stream_type!=1||strcmp(a->type,zsp_types[kind]))return SSC_INVALID;
 /* Same already-qualified empty sns_std_request as ATTR/DISABLE, now514.
  * No rate for an on-change endpoint, no guessed streaming100Hz. */
 int rc=ssa_request(uid,SSA_ATTR_REQ,0,out,cap,n);if(rc)return rc;
 if(*n!=42||out[25]!=0x15){*n=0;return SSC_INVALID;}put(out+26,ZSP_ON_CHANGE,4);return 0;
}
