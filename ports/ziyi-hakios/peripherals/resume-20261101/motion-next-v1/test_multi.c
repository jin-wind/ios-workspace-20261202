/* HOST synthetic fixtures only; no physical registry writes. */
#include "multisensor_codec.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void){
 struct ssa_attrs a={.seen=(1u<<2)|(1u<<3)|(1u<<6)|(1u<<16),.available=1,.stream_type=0,.nrates=2,.rate={0x42c80000,0x42480000}};
 struct zsm_config c;for(unsigned k=0;k<3;k++){strcpy(a.type,zsm_types[k]);assert(!zsm_choose(k,&a,&c)&&c.message==513&&c.rate_bits==0x42480000);}
 a.stream_type=1;a.nrates=0;strcpy(a.type,"ambient_light");assert(!zsm_choose(ZSM_AMBIENT_LIGHT,&a,&c)&&c.message==514&&c.rate_bits==0);
 unsigned char request[64];size_t n;assert(!zsm_request((ssc_suid){1,2},c,request,sizeof(request),&n)&&n==42&&request[26]==2&&request[27]==2);
 strcpy(a.type,"light");assert(zsm_choose(ZSM_AMBIENT_LIGHT,&a,&c)<0);
 unsigned char xyz[]={0x0a,12,0,0,0x80,0x3f,0,0,0,0xc0,0,0,0x20,0x41,0x10,3};struct zsm_value v;
 for(unsigned k=0;k<3;k++)assert(!zsm_decode(k,1025,xyz,sizeof(xyz),100,&v)&&v.count==3&&v.status==3);
 assert(zsm_decode(ZSM_PROXIMITY,1025,xyz,sizeof(xyz),100,&v)<0);
 unsigned char als[]={0x0a,8,0,0,0x20,0x41,0,0,0x48,0x43,0x10,3};
 assert(!zsm_decode(ZSM_AMBIENT_LIGHT,1025,als,sizeof(als),100,&v)&&v.count==2); /* lux + raw ADC, NOT CCT */
 unsigned char near[]={8,1,16,0x90,3,24,3};
 assert(!zsm_decode(ZSM_PROXIMITY,769,near,sizeof(near),100,&v)&&v.near==1&&v.raw_adc==400&&v.status==3);
 assert(!zsm_decode(ZSM_PROXIMITY,1031,near,sizeof(near),100,&v));
 assert(zsm_decode(ZSM_PROXIMITY,769,near,sizeof(near)-2,100,&v)<0);
 puts("PASS HOST typed gyro/mag/ambient_light/proximity config+event cases; no native support claim");return 0;
}
