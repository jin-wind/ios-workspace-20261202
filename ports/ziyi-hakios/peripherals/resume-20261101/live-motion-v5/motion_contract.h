#ifndef ZIYI_MOTION_CONTRACT_H
#define ZIYI_MOTION_CONTRACT_H
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "ziyi_live.h"
static const char *const motion_types[]={"accel","gyro","mag"};
static const char *const motion_units[]={"g","rad/s","uT"};
/* Apple primary AppleHIDUsageTables + actual20F66 IOHIDEvent exports. */
static const unsigned motion_usage[]={3,9,10},motion_event_type[]={13,20,21};
static unsigned motion_index(const char *type){for(unsigned i=0;i<3;i++)if(!strcmp(type,motion_types[i]))return i;return 3;}
static unsigned motion_interval(uint32_t bits){
 float rate;memcpy(&rate,&bits,sizeof(rate));
 if(!isfinite(rate)||rate<=0)return 0;double us=ceil(1000000.0/(double)rate);
 return us>=1&&us<=UINT32_MAX?(unsigned)us:0;
}
static unsigned motion_values(unsigned index,const struct zlm_frame *f,double out[3]){
 float raw[3];memcpy(raw,f->xyz_bits,sizeof(raw));if(index>=3)return 0;
 for(unsigned i=0;i<3;i++){
  if(!isfinite(raw[i]))return 0;
  out[i]=index==0?-(double)raw[i]/9.80665:(double)raw[i];
  /* Actual C constructors encode16.16; do not silently overflow that ABI. */
  if(out[i]<-32768.0||out[i]>=32768.0)return 0;
 }
 return 1;
}
#endif
