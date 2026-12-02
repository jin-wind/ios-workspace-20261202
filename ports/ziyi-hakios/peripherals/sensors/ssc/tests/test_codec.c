#include "ssc_codec.h"
#include "fixtures.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define DECODE(name) ssc_decode_report(SSC_REPORT,fx_##name,sizeof(fx_##name),&r)
int main(void) {
 ssc_report r,old; ssc_response resp; uint8_t b[110]; size_t n;
 memset(b,0xa5,sizeof b);
 assert(!ssc_encode_lookup("accel",5,0,0,b,sizeof b,&n));
 assert(n==sizeof fx_request && !memcmp(b,fx_request,n)); assert(b[n]==0xa5);
 for(size_t i=0;i<n;i++) {
  memset(b,0xa5,sizeof b); size_t z=99;
  assert(ssc_encode_lookup("accel",5,0,0,b,i,&z)==SSC_LIMIT && z==0);
  for(size_t j=0;j<sizeof b;j++) assert(b[j]==0xa5);
 }
 char max[64]; memset(max,'a',sizeof max);
 assert(!ssc_encode_lookup(max,63,1,1,b,sizeof b,&n)&&n==109);
 assert(ssc_encode_lookup(max,64,0,0,b,sizeof b,&n)==SSC_INVALID);
 assert(ssc_encode_lookup("",0,0,0,b,sizeof b,&n)==SSC_INVALID);
 assert(ssc_encode_lookup("a",1,2,0,b,sizeof b,&n)==SSC_INVALID);
 assert(!DECODE(report)); assert(r.client_id==123 && r.event_count==1);
 assert(r.events[0].timestamp==12345 && r.events[0].suid_count==2);
 assert(!strcmp(r.events[0].data_type,"accel"));
 assert(r.events[0].suids[0].low==1 && r.events[0].suids[1].high==4);
 old=r;
 for(size_t i=0;i<sizeof fx_report;i++) {
  assert(ssc_decode_report(SSC_REPORT,fx_report,i,&r)!=0);
  assert(!memcmp(&r,&old,sizeof r));
 }
 assert(!DECODE(unknown)); assert(!memcmp(&r,&old,sizeof r));
 assert(!DECODE(done) && r.events[0].message_id==769);
 assert(!DECODE(zero_suids) && r.events[0].suid_count==0);
 assert(DECODE(missing)==SSC_INVALID);
 assert(DECODE(overlong)==SSC_INVALID); assert(DECODE(overflow)==SSC_INVALID);
 assert(DECODE(oversized)==SSC_INVALID); assert(DECODE(duplicate)==SSC_INVALID);
 assert(DECODE(wrongwire)==SSC_INVALID); assert(DECODE(too_many_suids)==SSC_LIMIT);
 assert(DECODE(too_many_events)==SSC_LIMIT); assert(DECODE(unknown_event)==SSC_UNSUPPORTED);
 assert(DECODE(wrong_source)==SSC_UNSUPPORTED);
 assert(!ssc_decode_response(SSC_REQUEST,fx_response,sizeof fx_response,&resp));
 assert(resp.result==0 && resp.error==0 && resp.has_client_id && resp.client_id==123 && resp.has_sns_result && !resp.sns_result);
 /* Complete mandatory response is valid even without optional TLVs. */
 assert(!ssc_decode_response(SSC_REQUEST,fx_response,7,&resp)&&!resp.has_client_id);
 for(size_t i=0;i<7;i++) assert(ssc_decode_response(SSC_REQUEST,fx_response,i,&resp));
 for(size_t i=8;i<18;i++) assert(ssc_decode_response(SSC_REQUEST,fx_response,i,&resp));
 uint8_t bad[128]; memcpy(bad,fx_report,sizeof fx_report);
 bad[14]=255; bad[15]=255;
 assert(ssc_decode_report(SSC_REPORT,bad,sizeof fx_report,&r)==SSC_LIMIT);
 /* Deterministic mutation stress, exercised under sanitizers. */
 for(size_t i=0;i<sizeof fx_report;i++) for(unsigned j=0;j<256;j++) {
  memcpy(bad,fx_report,sizeof fx_report); bad[i]=(uint8_t)j;
  (void)ssc_decode_report(SSC_REPORT,bad,sizeof fx_report,&r);
 }
 puts("PASS: golden request/response/events, truncation, unknown fields, limits, varints, mutations");
 return 0;
}
