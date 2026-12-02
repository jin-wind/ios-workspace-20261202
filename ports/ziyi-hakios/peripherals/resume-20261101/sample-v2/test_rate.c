/* HOST tests of actual native advertised rates, not generated sensor data. */
#include "ssa_codec.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void){
 struct ssa_attrs a={.seen=0x21005f,.available=1,.physical=1,.stream_type=0,.nrates=4,
  .rate={0x42480000,0x42c80000,0x43480000,0x43c80000}};
 strcpy(a.type,"accel");strcpy(a.name,"bmi3x0");strcpy(a.vendor,"BOSCH");
 uint32_t rate=ssa_pick_rate(&a);assert(rate==0x42480000);
 uint8_t out[80];size_t n=0;
 /* Synthetic target here is only an encoder fixture; production uses fresh UID. */
 assert(ssa_request((ssc_suid){1,2},SSA_CONFIG,rate,out,sizeof(out),&n)==0);
 assert(n==49&&out[40]==13&&out[41]==0&&out[42]==0&&out[43]==0x48&&out[44]==0x42);
 a.rate[0]=0x43c80000;a.rate[3]=0x42480000;assert(ssa_pick_rate(&a)==0x42480000);
 assert(ssa_request((ssc_suid){1,2},SSA_CONFIG,0x7fc00000,out,sizeof(out),&n)<0&&n==0);
 puts("PASS HOST native-rate case: actual50/100/200/400 -> min50/config IEEE42480000; order independent; NaN still rejected");return 0;
}
