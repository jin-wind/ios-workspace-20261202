/* Derived from ../sensors/ssc/ssc_codec.c; only caller-owned scratch change. */
#include "ssc_codec.h"
#include <string.h>

typedef struct { const uint8_t *p; size_t n; } span;
typedef struct { uint32_t id; unsigned wire; uint64_t v; span bytes; } field;
static uint64_t le(const uint8_t *p, unsigned n) {
 uint64_t v=0; for(unsigned i=0;i<n;i++) v|=(uint64_t)p[i]<<(8*i); return v;
}
static void put(uint8_t *p, uint64_t v, unsigned n) {
 for(unsigned i=0;i<n;i++) p[i]=(uint8_t)(v>>(8*i));
}
static int take(span *s, size_t n, span *v) {
 if(n>s->n) return SSC_INVALID;
 v->p=s->p; v->n=n; s->p+=n; s->n-=n; return 0;
}
static int varint(span *s, uint64_t *v) {
 *v=0;
 for(unsigned i=0;i<10;i++) {
  if(!s->n) return SSC_INVALID;
  uint8_t b=*s->p++; s->n--;
  if(i==9 && b>1) return SSC_INVALID;
  *v|=(uint64_t)(b&127)<<(i*7);
  if(!(b&128)) return (i && !b)?SSC_INVALID:0;
 }
 return SSC_INVALID;
}
static int next(span *s, field *f) {
 uint64_t tag,n; memset(f,0,sizeof(*f));
 if(varint(s,&tag)||tag<8||tag>UINT32_MAX) return SSC_INVALID;
 f->id=(uint32_t)(tag>>3); f->wire=(unsigned)(tag&7);
 switch(f->wire) {
 case 0: return varint(s,&f->v);
 case 1: n=8; break;
 case 5: n=4; break;
 case 2:
  if(varint(s,&n)||n>s->n) return SSC_INVALID;
  return take(s,(size_t)n,&f->bytes);
 default: return SSC_INVALID;
 }
 if(take(s,(size_t)n,&f->bytes)) return SSC_INVALID;
 f->v=le(f->bytes.p,(unsigned)n); return 0;
}
static int singular(unsigned *seen, unsigned bit, unsigned wire, field f) {
 if((*seen&bit)||f.wire!=wire) return SSC_INVALID;
 *seen|=bit; return 0;
}
static int uid(span s, ssc_suid *out) {
 unsigned seen=0; field f;
 while(s.n) {
  if(next(&s,&f)) return SSC_INVALID;
  if(f.id==1||f.id==2) {
   if(singular(&seen,1u<<(f.id-1),1,f)) return SSC_INVALID;
   if(f.id==1) out->low=f.v; else out->high=f.v;
  }
 }
 return seen==3?0:SSC_INVALID;
}
static int type_ok(const uint8_t *s, size_t n) {
 if(!n||n>SSC_MAX_TYPE) return 0;
 for(size_t i=0;i<n;i++) if(s[i]<32||s[i]>126) return 0;
 return 1;
}
static int suid_event(span s, ssc_event *out) {
 unsigned seen=0; field f;
 while(s.n) {
  if(next(&s,&f)) return SSC_INVALID;
  if(f.id==1) {
   if(singular(&seen,1,2,f)||!type_ok(f.bytes.p,f.bytes.n)) return SSC_INVALID;
   memcpy(out->data_type,f.bytes.p,f.bytes.n); out->data_type_len=f.bytes.n;
  } else if(f.id==2) {
   if(f.wire!=2) return SSC_INVALID;
   if(out->suid_count==SSC_MAX_SUIDS) return SSC_LIMIT;
   if(uid(f.bytes,&out->suids[out->suid_count++])) return SSC_INVALID;
  }
 }
 return seen==1?0:SSC_INVALID;
}
static int event(span s, ssc_event *out) {
 unsigned seen=0; field f; span payload={0};
 while(s.n) {
  if(next(&s,&f)) return SSC_INVALID;
  if(f.id==1) {
   if(singular(&seen,1,5,f)) return SSC_INVALID;
   out->message_id=(uint32_t)f.v;
  } else if(f.id==2) {
   if(singular(&seen,2,1,f)) return SSC_INVALID;
   out->timestamp=f.v;
  } else if(f.id==3) {
   if(singular(&seen,4,2,f)) return SSC_INVALID;
   payload=f.bytes;
  }
 }
 if(seen!=7) return SSC_INVALID;
 if(out->message_id==SSC_SUID_EVENT) return suid_event(payload,out);
 if(out->message_id!=SSC_DISCOVERY_DONE) return SSC_UNSUPPORTED;
 while(payload.n) if(next(&payload,&f)) return SSC_INVALID;
 return 0;
}
static int client_events(span s, ssc_report *out) {
 unsigned seen=0; field f; int rc;
 while(s.n) {
  if(next(&s,&f)) return SSC_INVALID;
  if(f.id==1) {
   if(singular(&seen,1,2,f)||uid(f.bytes,&out->source)) return SSC_INVALID;
  } else if(f.id==2) {
   if(f.wire!=2) return SSC_INVALID;
   if(out->event_count==SSC_MAX_EVENTS) return SSC_LIMIT;
   rc=event(f.bytes,&out->events[out->event_count++]); if(rc) return rc;
  }
 }
 if(seen!=1) return SSC_INVALID;
 if(out->source.low!=SSC_LOOKUP_UID||out->source.high!=SSC_LOOKUP_UID)
  return SSC_UNSUPPORTED;
 return 0;
}
static int tlv(span *s, unsigned *id, span *v) {
 if(s->n<3) return SSC_INVALID;
 *id=s->p[0]; size_t n=(size_t)le(s->p+1,2); s->p+=3; s->n-=3;
 return take(s,n,v);
}
int ssc_decode_response(uint16_t message_id,const uint8_t *p,size_t n,ssc_response *out) {
 if(!p||!out) return SSC_INVALID;
 if(message_id!=SSC_REQUEST) return SSC_UNSUPPORTED;
 if(n>SSC_MAX_BODY) return SSC_LIMIT;
 ssc_response r={0}; span s={p,n},v; unsigned id,seen=0;
 while(s.n) {
  if(tlv(&s,&id,&v)) return SSC_INVALID;
  unsigned bit=id==2?1:id==16?2:id==17?4:0;
  if(!bit) continue;
  if(seen&bit) return SSC_INVALID;
  seen|=bit;
  if(id==2) { if(v.n!=4) return SSC_INVALID; r.result=(uint16_t)le(v.p,2); r.error=(uint16_t)le(v.p+2,2); }
  if(id==16) { if(v.n!=8) return SSC_INVALID; r.client_id=le(v.p,8); r.has_client_id=1; }
  if(id==17) { if(v.n!=4) return SSC_INVALID; r.sns_result=(uint32_t)le(v.p,4); r.has_sns_result=1; }
 }
 if(!(seen&1)) return SSC_INVALID;
 *out=r; return 0;
}
int ssc_decode_report_scratch(uint16_t message_id,const uint8_t *p,size_t n,ssc_report *out,ssc_report *scratch) {
 if(!p||!out||!scratch||out==scratch) return SSC_INVALID;
 size_t max=message_id==SSC_REPORT?1000:message_id==SSC_JUMBO_REPORT?10240:0;
 if(!max) return SSC_UNSUPPORTED;
 if(n>SSC_MAX_BODY) return SSC_LIMIT;
 ssc_report *r=scratch; memset(r,0,sizeof(*r)); span s={p,n},v,payload={0}; unsigned id,seen=0;
 while(s.n) {
  if(tlv(&s,&id,&v)) return SSC_INVALID;
  if(id==1) {
   if((seen&1)||v.n!=8) return SSC_INVALID;
   seen|=1; r->client_id=le(v.p,8);
  } else if(id==2) {
   if((seen&2)||v.n<2) return SSC_INVALID;
   seen|=2; size_t len=(size_t)le(v.p,2);
   if(len>max) return SSC_LIMIT;
   if(len!=v.n-2) return SSC_INVALID;
   payload.p=v.p+2; payload.n=len;
  }
 }
 if(seen!=3) return SSC_INVALID;
 int rc=client_events(payload,r); if(rc) return rc;
 *out=*r; return 0;
}
#if !defined(SSC_NO_STACK_COMPAT) && !defined(KERNEL)
int ssc_decode_report(uint16_t message_id,const uint8_t *p,size_t n,ssc_report *out) {
 ssc_report scratch;
 return ssc_decode_report_scratch(message_id,p,n,out,&scratch);
}
#endif
int ssc_encode_lookup(const char *type,size_t len,unsigned updates,unsigned default_only,
 uint8_t *out,size_t cap,size_t *written) {
 if(!written) return SSC_INVALID;
 *written=0;
 if(!type||!out||updates>1||default_only>1||!type_ok((const uint8_t*)type,len)) return SSC_INVALID;
 /* All lengths fit one-byte protobuf varints under the 63-byte type bound. */
 size_t pb=41+len,total=pb+5;
 if(cap<total) return SSC_LIMIT;
 uint8_t b[109]; size_t i=0;
 b[i++]=1; put(b+i,pb+2,2); i+=2; put(b+i,pb,2); i+=2;
 b[i++]=0x0a; b[i++]=18; b[i++]=9; put(b+i,SSC_LOOKUP_UID,8); i+=8;
 b[i++]=17; put(b+i,SSC_LOOKUP_UID,8); i+=8;
 b[i++]=0x15; put(b+i,SSC_SUID_REQ,4); i+=4;
 b[i++]=0x1a; b[i++]=4; b[i++]=8; b[i++]=1; b[i++]=16; b[i++]=0;
 b[i++]=0x22; b[i++]=(uint8_t)(len+8);
 b[i++]=0x12; b[i++]=(uint8_t)(len+6);
 b[i++]=0x0a; b[i++]=(uint8_t)len; memcpy(b+i,type,len); i+=len;
 b[i++]=16; b[i++]=(uint8_t)updates; b[i++]=24; b[i++]=(uint8_t)default_only;
 memcpy(out,b,i); *written=i; return 0;
}
