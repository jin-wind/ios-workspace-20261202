/* HOST-only API mocks. No IOKit is linked, no real HID service/device is made.
 * Includes actual production make/set/get/finish code; worker/constructor never
 * runs. CF dictionaries are ordinary HOST memory. */
#define ZLM_HOST_TEST 1
#include "motion_hid.c"
#include <assert.h>
static unsigned creates,fail_first,fail_all,removed,dispatched;
static int client_types[3];
Client IOHIDEventSystemClientCreateWithType(CFAllocatorRef a,int type,CFDictionaryRef p){
 (void)a;(void)p;assert(creates<3);client_types[creates]=type;
 return (Client)CFDictionaryCreateMutable(NULL,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
}
void IOHIDEventSystemClientScheduleWithDispatchQueue(Client c,dispatch_queue_t q){assert(c&&q);}
Service IOHIDVirtualServiceClientCreateWithCallbacks(Client c,CFDictionaryRef p,const struct callbacks *callbacks,void *target,void *ctx){
 assert(c&&p&&callbacks==&cb&&!target&&(uintptr_t)ctx==creates+1);creates++;
 if(fail_all||(fail_first&&creates==1))return NULL;
 return (Service)CFRetain(CFSTR("HOST-MOCK-SERVICE-NOT-HARDWARE"));
}
Boolean IOHIDVirtualServiceClientRemove(Service s){(void)s;removed++;return true;}
Boolean IOHIDVirtualServiceClientDispatchEvent(Service s,Event e){(void)s;(void)e;dispatched++;return true;}
Event IOHIDEventCreateAccelerometerEvent(CFAllocatorRef a,uint64_t t,double x,double y,double z,uint32_t o){
 (void)a;(void)t;(void)x;(void)y;(void)z;(void)o;assert(!"no event generation is allowed in bootstrap-only tests");return NULL;
}
void IOHIDEventSetIntegerValue(Event e,uint32_t field,CFIndex n){(void)e;(void)field;(void)n;}
static void reset(void){
 creates=fail_first=fail_all=removed=dispatched=0;state.opened=state.interval=state.stopping=state.requested=state.attempt=state.finished=state.missing_keys=0;
}
int main(void){
 struct zlm_frame f={.uid_low=1,.uid_high=2};strcpy(f.name,"HOST-MOCK");strcpy(f.vendor,"HOST-ONLY");
 Client c;dispatch_queue_t q;
 reset();Service s=make(&c,&q,&f);assert(s&&c&&q&&creates==1&&!state.opened&&!removed&&!dispatched);
 /* The consumer may subscribe NOW: a genuine open callback follows publication. */
 assert(set_(NULL,(void*)1,s,CFSTR("DeviceOpenedByEventSystem"),kCFBooleanTrue));assert(state.opened);
 finish_supply();CFNumberRef rate=number(20000);assert(!set_(NULL,(void*)1,s,CFSTR("ReportInterval"),rate));CFRelease(rate);
 CFTypeRef prop=get_(NULL,(void*)1,s,CFSTR("Product"));assert(prop&&CFEqual(prop,CFSTR("HOST-MOCK")));CFRelease(prop);assert(!removed&&!dispatched);
 reset();fail_first=1;s=make(&c,&q,&f);assert(s&&creates==2&&client_types[0]==4&&client_types[1]==3&&!state.opened);
 assert(!set_(NULL,(void*)1,s,CFSTR("DeviceOpenedByEventSystem"),kCFBooleanTrue)&&!state.opened); /* stale failed-client callback */
 assert(set_(NULL,(void*)2,s,CFSTR("DeviceOpenedByEventSystem"),kCFBooleanTrue)&&state.opened);
 reset();fail_all=1;s=make(&c,&q,&f);assert(!s&&!c&&!q&&creates==3&&!removed&&!dispatched);
 puts("PASS HOST: publication before demand-open; no2s destruction; fresh-client fallback; stale callback rejected; retained contexts safe; no fake events/unregister");
 return 0;
}
