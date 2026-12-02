/* Wire contracts: pinned Qualcomm sns_client/std/std_type/std_sensor/accel.
 * Strict bounded reader derived from our qualified ssc_codec.c. Sunfish sns.c
 * cross-checks legacy attribute sint64 wire0 (zigzag), vs new sfixed64 wire1.
 * No Sunfish board address, guessed UID, fixed model or fabricated data. */
#include "ssa_codec.h"
#include <string.h>
typedef struct { const uint8_t *p; size_t n; } span;
typedef struct { uint32_t id; unsigned wire; uint64_t v; span b; } field;
static uint64_t le(const uint8_t *p,unsigned n){uint64_t v=0;for(unsigned i=0;i<n;i++)v|=(uint64_t)p[i]<<(8*i);return v;}
static void put(uint8_t *p,uint64_t v,unsigned n){for(unsigned i=0;i<n;i++)p[i]=(uint8_t)(v>>(8*i));}
static int take(span *s,size_t n,span *v){if(n>s->n)return SSC_INVALID;*v=(span){s->p,n};s->p+=n;s->n-=n;return 0;}
static int varint(span *s,uint64_t *v){
 *v=0;for(unsigned i=0;i<10;i++){if(!s->n)return SSC_INVALID;uint8_t b=*s->p++;s->n--;
 if(i==9&&b>1)return SSC_INVALID;*v|=(uint64_t)(b&127)<<(i*7);
 if(!(b&128))return i&&!b?SSC_INVALID:0;}return SSC_INVALID;
}
static int next(span *s,field *f){
 uint64_t t,n;memset(f,0,sizeof(*f));if(varint(s,&t)||t<8||t>UINT32_MAX)return SSC_INVALID;
 f->id=(uint32_t)(t>>3);f->wire=(unsigned)(t&7);
 switch(f->wire){case 0:return varint(s,&f->v);case 1:n=8;break;case 5:n=4;break;
 case 2:if(varint(s,&n)||n>s->n)return SSC_INVALID;return take(s,(size_t)n,&f->b);default:return SSC_INVALID;}
 if(take(s,(size_t)n,&f->b))return SSC_INVALID;f->v=le(f->b.p,(unsigned)n);return 0;
}
static int one(unsigned *seen,unsigned bit,unsigned wire,field f){if((*seen&bit)||f.wire!=wire)return SSC_INVALID;*seen|=bit;return 0;}
static int uid(span s,ssc_suid *u){
 unsigned seen=0;field f;while(s.n){if(next(&s,&f))return SSC_INVALID;
 if(f.id==1||f.id==2){if(one(&seen,1u<<(f.id-1),1,f))return SSC_INVALID;if(f.id==1)u->low=f.v;else u->high=f.v;}}
 return seen==3?0:SSC_INVALID;
}
static int event(span s,struct ssa_event *e){
 unsigned seen=0;field f;while(s.n){if(next(&s,&f))return SSC_INVALID;
 if(f.id==1){if(one(&seen,1,5,f))return SSC_INVALID;e->message_id=(uint32_t)f.v;}
 else if(f.id==2){if(one(&seen,2,1,f))return SSC_INVALID;e->timestamp=f.v;}
 else if(f.id==3){if(one(&seen,4,2,f))return SSC_INVALID;e->payload=f.b.p;e->bytes=f.b.n;}}
 return seen==7?0:SSC_INVALID;
}
int ssa_report_decode(uint16_t msg,const uint8_t *p,size_t n,struct ssa_report *out){
 if(!p||!out)return SSC_INVALID;unsigned max=msg==SSC_REPORT?1000:msg==SSC_JUMBO_REPORT?10240:0;
 if(!max)return SSC_UNSUPPORTED;if(n>SSC_MAX_BODY)return SSC_LIMIT;
 struct ssa_report r={0};span s={p,n},v,b={0};unsigned seen=0;
 while(s.n){if(s.n<3)return SSC_INVALID;unsigned id=s.p[0];size_t len=(size_t)le(s.p+1,2);s.p+=3;s.n-=3;
 if(take(&s,len,&v))return SSC_INVALID;
 if(id==1){if((seen&1)||v.n!=8)return SSC_INVALID;seen|=1;r.client=le(v.p,8);}
 if(id==2){if((seen&2)||v.n<2)return SSC_INVALID;seen|=2;len=(size_t)le(v.p,2);
 if(len>max)return SSC_LIMIT;if(len!=v.n-2)return SSC_INVALID;b=(span){v.p+2,len};}}
 if(seen!=3)return SSC_INVALID;seen=0;field f;
 while(b.n){if(next(&b,&f))return SSC_INVALID;
 if(f.id==1){if(one(&seen,1,2,f)||uid(f.b,&r.source))return SSC_INVALID;}
 if(f.id==2){if(f.wire!=2)return SSC_INVALID;if(r.count==SSC_MAX_EVENTS)return SSC_LIMIT;
 if(event(f.b,&r.event[r.count++]))return SSC_INVALID;}}
 if(seen!=1)return SSC_INVALID;*out=r;return 0;
}
static int request(ssc_suid u,uint32_t msg,uint32_t rate,uint8_t *out,size_t cap,size_t *written,unsigned typed){
 if(!written)return SSC_INVALID;*written=0;if(!out||(!u.low&&!u.high)||
 (u.low==SSC_LOOKUP_UID&&u.high==SSC_LOOKUP_UID))return SSC_INVALID;
 if(msg!=SSA_ATTR_REQ&&msg!=SSA_CONFIG&&msg!=SSA_DISABLE)return SSC_UNSUPPORTED;
 if(msg==SSA_CONFIG&&(typed?(!rate||rate>=0x7f800000u):(rate<0x3f800000u||rate>0x43c80000u)))return SSC_INVALID;
 uint8_t b[64];size_t i=5;b[0]=1;
 b[i++]=10;b[i++]=18;b[i++]=9;put(b+i,u.low,8);i+=8;b[i++]=17;put(b+i,u.high,8);i+=8;
 b[i++]=21;put(b+i,msg,4);i+=4;
 b[i++]=26;b[i++]=4;b[i++]=8;b[i++]=1;b[i++]=16;b[i++]=0; /* APSS, wakeup */
 b[i++]=34;b[i++]=msg==SSA_CONFIG?7:0; /* required empty sns_std_request for attr/disable */
 if(msg==SSA_CONFIG){b[i++]=18;b[i++]=5;b[i++]=13;put(b+i,rate,4);i+=4;}
 put(b+1,i-3,2);put(b+3,i-5,2);
 b[i++]=0x10;b[i++]=1;b[i++]=0;b[i++]=1; /* optional use_jumbo_report */
 if(cap<i)return SSC_LIMIT;memcpy(out,b,i);*written=i;return 0;
}
int ssa_request(ssc_suid u,uint32_t msg,uint32_t rate,uint8_t *out,size_t cap,size_t *written){
 return request(u,msg,rate,out,cap,written,0);
}
int ssa_request_typed(ssc_suid u,uint32_t msg,uint32_t rate,uint8_t *out,size_t cap,size_t *written){
 return request(u,msg,rate,out,cap,written,1);
}
/* Selected standard attributes only. Other values are structurally walked,
 * with bounded recursion, but are never made into invented capabilities. */
struct value {char str[96];uint32_t rate[SSA_RATES],nf;uint64_t integer;unsigned hs,hi,hb,boolean,iw;};
static int value(span s,struct value *v,unsigned depth){
 if(depth>3)return SSC_LIMIT;field f,g;unsigned kind;
 while(s.n){if(next(&s,&f))return SSC_INVALID;if(f.id!=1)continue;if(f.wire!=2)return SSC_INVALID;
 span d=f.b;kind=0;while(d.n){if(next(&d,&g))return SSC_INVALID;if(g.id<1||g.id>5)continue;
 if(kind)return SSC_INVALID;kind=g.id;
 if(g.id==1){if(g.wire!=2)return SSC_INVALID;int rc=value(g.b,v,depth+1);if(rc)return rc;}
 else if(g.id==2){if(g.wire!=2)return SSC_INVALID;if(!v->hs){size_t n=g.b.n;
 if(n&&g.b.p[n-1]==0)n--;if(n>=sizeof(v->str))return SSC_LIMIT;
 for(size_t i=0;i<n;i++)if(g.b.p[i]<32||g.b.p[i]>126)return SSC_INVALID;
 memcpy(v->str,g.b.p,n);v->str[n]=0;v->hs=1;}}
 else if(g.id==3){if(g.wire!=5)return SSC_INVALID;if(v->nf==SSA_RATES)return SSC_LIMIT;v->rate[v->nf++]=(uint32_t)g.v;}
 else if(g.id==4){if(g.wire!=1&&g.wire!=0)return SSC_INVALID;if(!v->hi){
 v->integer=g.wire==1?g.v:(g.v>>1)^(UINT64_C(0)-(g.v&1));v->hi=1;}v->iw|=1u<<g.wire;}
 else {if(g.wire!=0||g.v>1)return SSC_INVALID;if(!v->hb){v->hb=1;v->boolean=(unsigned)g.v;}}
 }}return 0;
}
int ssa_attrs_decode(const uint8_t *p,size_t n,struct ssa_attrs *out){
 if(!p||!out||n>10240)return SSC_INVALID;struct ssa_attrs a={0};span s={p,n};field f,g;
 while(s.n){if(next(&s,&f))return SSC_INVALID;if(f.id!=1)continue;if(f.wire!=2)return SSC_INVALID;
 span d=f.b,payload={0};unsigned seen=0;uint32_t id=~0u;
 while(d.n){if(next(&d,&g))return SSC_INVALID;if(g.id==1){if(one(&seen,1,0,g))return SSC_INVALID;id=(uint32_t)g.v;}
 if(g.id==2){if(one(&seen,2,2,g))return SSC_INVALID;payload=g.b;}}
 if(seen!=3||++a.count>128)return SSC_INVALID;
 /* Walk selected values only: don't reject unknown future attributes for
  * semantics we neither use nor claim to support. */
 if(id!=0&&id!=1&&id!=2&&id!=3&&id!=4&&id!=6&&id!=16&&id!=21)continue;
 if(a.seen&(1u<<id))return SSC_INVALID;
 struct value v={0};int rc=value(payload,&v,0);if(rc)return rc;
 if((id<=2&&!v.hs)||(id==3&&!v.hb)||(id==4&&!v.hi)||(id==6&&!v.nf)||
 (id==16&&!v.hi)||(id==21&&!v.hb))return SSC_INVALID;
 a.seen|=1u<<id;a.integer_wire_mask|=v.iw;
 if(id==0)memcpy(a.name,v.str,sizeof(a.name));if(id==1)memcpy(a.vendor,v.str,sizeof(a.vendor));
 if(id==2){if(strlen(v.str)>=sizeof(a.type))return SSC_LIMIT;memcpy(a.type,v.str,strlen(v.str)+1);}
 if(id==3)a.available=v.boolean;if(id==4)a.version=v.integer;
 if(id==6){a.nrates=v.nf;memcpy(a.rate,v.rate,sizeof(a.rate));}
 if(id==16)a.stream_type=v.integer;if(id==21)a.physical=v.boolean;
 }*out=a;return 0;
}
uint32_t ssa_pick_rate(const struct ssa_attrs *a){
 const uint32_t need=(1u<<2)|(1u<<3)|(1u<<6)|(1u<<16);uint32_t rate=0;
 if(!a||(a->seen&need)!=need||strcmp(a->type,"accel")||!a->available||a->stream_type||a->nrates>SSA_RATES)return 0;
 for(unsigned i=0;i<a->nrates;i++)if(a->rate[i]>=0x3f800000u&&a->rate[i]<=0x43c80000u&&(!rate||a->rate[i]<rate))rate=a->rate[i];
 return rate;
}
uint32_t ssa_pick_rate_typed(const struct ssa_attrs *a,const char *type){
 const uint32_t need=(1u<<2)|(1u<<3)|(1u<<6)|(1u<<16)|(1u<<21);uint32_t rate=0;
 if(!type||(strcmp(type,"accel")&&strcmp(type,"gyro")&&strcmp(type,"mag"))||!a||(a->seen&need)!=need||
    strcmp(a->type,type)||!a->available||!a->physical||a->stream_type||a->nrates>SSA_RATES)return 0;
 for(unsigned i=0;i<a->nrates;i++)if(a->rate[i]&&a->rate[i]<0x7f800000u&&(!rate||a->rate[i]<rate))rate=a->rate[i];
 return rate;
}
int ssa_sample_decode(const uint8_t *p,size_t n,uint64_t ts,struct ssa_sample *out){
 if(!p||!out||n>10240)return SSC_INVALID;struct ssa_sample v={.timestamp=ts};span s={p,n};field f;unsigned count=0,seen=0;
 while(s.n){if(next(&s,&f))return SSC_INVALID;if(f.id==1){
 if(f.wire!=5&&f.wire!=2)return SSC_INVALID;
 span data=f.b;if(data.n%4)return SSC_INVALID;
 while(data.n){if(count==3)return SSC_LIMIT;uint32_t bits=(uint32_t)le(data.p,4);
 if((bits&0x7f800000u)==0x7f800000u)return SSC_INVALID;v.xyz[count++]=bits;data.p+=4;data.n-=4;}}
 else if(f.id==2){if(one(&seen,1,0,f)||f.v>3)return SSC_INVALID;v.status=(uint32_t)f.v;}}
 if(count!=3||seen!=1)return SSC_INVALID;*out=v;return 0;
}
int ssa_error_decode(const uint8_t *p,size_t n,uint32_t *out){
 if(!p||!out)return SSC_INVALID;span s={p,n};field f;unsigned seen=0;uint32_t value=0;
 while(s.n){if(next(&s,&f))return SSC_INVALID;if(f.id==1){if(one(&seen,1,0,f)||f.v>UINT32_MAX)return SSC_INVALID;value=(uint32_t)f.v;}}
 if(seen!=1)return SSC_INVALID;*out=value;return 0;
}
