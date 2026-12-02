/* HOST mocks only: actual production properties/callbacks/conversions/routing.
 * No IOKit link, no real service, worker/constructor never runs. */
#define ZLM_HOST_TEST 1
#include "motion_hid.c"
#include <assert.h>
static unsigned active_index,creates[3],dispatches,event_kind;
static double captured[3];static uint64_t captured_time;
Client IOHIDEventSystemClientCreateWithType(CFAllocatorRef a,int type,CFDictionaryRef p){
 (void)a;(void)p;assert(type==(creates[active_index]?3:4));return (Client)CFRetain(CFSTR("HOST-MOCK-CLIENT"));
}
void IOHIDEventSystemClientScheduleWithDispatchQueue(Client c,dispatch_queue_t q){assert(c&&q);}
Service IOHIDVirtualServiceClientCreateWithCallbacks(Client c,CFDictionaryRef props,const struct callbacks *callbacks,void *target,void *ctx){
 assert(c&&props&&callbacks==&cb&&target==&sensors[active_index]);assert((uintptr_t)ctx==++creates[active_index]);
 if(creates[active_index]==1)return NULL;return (Service)CFRetain(CFSTR("HOST-MOCK-SERVICE"));
}
Boolean IOHIDVirtualServiceClientDispatchEvent(Service s,Event e){assert(s&&e);dispatches++;return true;}
static Event event_(unsigned kind,uint64_t ts,double x,double y,double z){event_kind=kind;captured_time=ts;captured[0]=x;captured[1]=y;captured[2]=z;return (Event)CFRetain(CFSTR("HOST-MOCK-EVENT"));}
Event IOHIDEventCreateAccelerometerEvent(CFAllocatorRef a,uint64_t t,double x,double y,double z,uint32_t o){assert(!a&&!o);return event_(13,t,x,y,z);}
Event IOHIDEventCreateGyroEvent(CFAllocatorRef a,uint64_t t,double x,double y,double z,uint32_t o){assert(!a&&!o);return event_(20,t,x,y,z);}
Event IOHIDEventCreateCompassEvent(CFAllocatorRef a,uint64_t t,double x,double y,double z,uint32_t o){assert(!a&&!o);return event_(21,t,x,y,z);}
void IOHIDEventSetIntegerValue(Event e,uint32_t f,CFIndex v){assert(e&&f==4&&v==1);}
static int prop(struct sensor_state *s,CFStringRef k){CFTypeRef x=get_(s,(void*)2,s->service,k);assert(x);int n=0;assert(CFNumberGetValue(x,kCFNumberIntType,&n));CFRelease(x);return n;}
int main(void){
 assert(sizeof(struct zlm_frame)==352&&ZLM_CHANNEL_END!=ZLM_END);
 assert(motion_interval(0x42480000)==20000&&motion_interval(0x41200000)==100000);
 assert(!motion_interval(0)&&!motion_interval(0x7f800000)&&!motion_interval(0xbf800000));
 for(unsigned i=0;i<3;i++){
  active_index=i;struct sensor_state *s=&sensors[i];struct zlm_frame f={.uid_low=i+1,.uid_high=i+100,.rate_bits=i==2?0x41200000:0x42480000,.receive_mach=12345};
  strcpy(f.name,"HOST-MOCK");strcpy(f.vendor,"HOST-ONLY");strcpy(f.type,motion_types[i]);
  s->service=make(s,&f);assert(s->service&&creates[i]==2&&!s->opened&&!dispatches);
  assert(prop(s,CFSTR("PrimaryUsagePage"))==0xff00&&prop(s,CFSTR("PrimaryUsage"))==(int)motion_usage[i]);
  assert(prop(s,CFSTR("ReportInterval"))==(i==2?100000:20000));
  assert(!set_(s,(void*)1,s->service,CFSTR("DeviceOpenedByEventSystem"),kCFBooleanTrue)&&!s->opened);
  assert(set_(s,(void*)2,s->service,CFSTR("DeviceOpenedByEventSystem"),kCFBooleanTrue)&&s->opened);
  CFNumberRef bad=number((int)s->min_interval-1),good=number((int)s->min_interval);
  assert(!set_(s,(void*)2,s->service,CFSTR("ReportInterval"),bad));
  assert(set_(s,(void*)2,s->service,CFSTR("ReportInterval"),good));CFRelease(bad);CFRelease(good);
  float v[3]={9.80665f,-2.0f,12.5f};memcpy(f.xyz_bits,v,sizeof(v));double converted[3];assert(motion_values(i,&f,converted));
  if(!i)assert(fabs(converted[0]+1)<1e-7);else assert(converted[0]==(double)v[0]&&converted[1]==-2&&converted[2]==12.5);
  Event e=create_event(i,&f,converted);assert(event_kind==motion_event_type[i]&&captured_time==12345&&!memcmp(converted,captured,sizeof(captured)));CFRelease(e);
  f.xyz_bits[0]=0x7fc00000;assert(!motion_values(i,&f,converted));
 }
 finish_supply(&sensors[0]);assert(sensors[0].finished&&!sensors[1].finished&&!sensors[2].finished);
 CFNumberRef n=number(20000);assert(!set_(&sensors[0],(void*)2,sensors[0].service,CFSTR("ReportInterval"),n));
 assert(set_(&sensors[1],(void*)2,sensors[1].service,CFSTR("ReportInterval"),n));CFRelease(n);
 for(unsigned i=1;i<3;i++)finish_supply(&sensors[i]);assert(!dispatches);
 puts("PASS HOST three distinct usages/event ABI/unit paths/rates; publication before real-open; isolated static contexts and finished gate; NO native callbacks claimed");return 0;
}
