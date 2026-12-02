/* HOST fixtures ONLY. No calibration/sample constants go into a kernel image. */
#include "ssc_ext.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
struct buf {uint8_t b[256];size_t n;};
static void floats(struct buf *b,unsigned id,unsigned n,unsigned packed){
 if(packed){b->b[b->n++]=(uint8_t)(id*8+2);b->b[b->n++]=(uint8_t)(n*4);}
 for(unsigned i=0;i<n;i++){
  if(!packed)b->b[b->n++]=(uint8_t)(id*8+5);
  uint32_t x=0x3f800000u+i;for(unsigned k=0;k<4;k++)b->b[b->n++]=(uint8_t)(x>>(8*k));
 }
}
int main(void){
 for(unsigned packed=0;packed<2;packed++){
  struct buf b={0};floats(&b,1,3,packed);floats(&b,2,3,packed);floats(&b,3,9,packed);
  b.b[b.n++]=32;b.b[b.n++]=3;b.b[b.n++]=45;b.b[b.n++]=7;b.b[b.n++]=0;b.b[b.n++]=0;b.b[b.n++]=0;
  struct zsp_cal3 c;assert(!zsp_cal3_decode(b.b,b.n,&c)&&c.nbias==3&&c.nscale==3&&c.nmatrix==9&&c.status==3&&c.has_cal_id&&c.cal_id==7);
  struct zsp_cal3 old=c;assert(zsp_cal3_decode(b.b,b.n-1,&c)&&!memcmp(&old,&c,sizeof(c)));
 }
 struct zsp_cal3 c;uint8_t status[]={32,0};assert(!zsp_cal3_decode(status,sizeof(status),&c)&&!c.nbias&&!c.nscale&&!c.nmatrix&&!c.has_cal_id&&!c.status);
 uint8_t donor_wrong[]={24,3};assert(zsp_cal3_decode(donor_wrong,sizeof(donor_wrong),&c)); /* field3 is MATRIX, not status */
 uint8_t missing[]={10,0};assert(zsp_cal3_decode(missing,sizeof(missing),&c));
 uint8_t duplicate[]={32,1,32,3};assert(zsp_cal3_decode(duplicate,sizeof(duplicate),&c));
 struct buf short_matrix={0};floats(&short_matrix,3,1,0);short_matrix.b[short_matrix.n++]=32;short_matrix.b[short_matrix.n++]=3;assert(zsp_cal3_decode(short_matrix.b,short_matrix.n,&c));
 struct buf nan={0};floats(&nan,1,3,1);nan.b[2]=0;nan.b[3]=0;nan.b[4]=0xc0;nan.b[5]=0x7f;nan.b[nan.n++]=32;nan.b[nan.n++]=3;assert(zsp_cal3_decode(nan.b,nan.n,&c));
 struct ssa_attrs a={.seen=(1u<<2)|(1u<<3)|(1u<<16)|(1u<<21),.available=1,.physical=1};strcpy(a.type,"mag");assert(zsp_cal_origin(&a)==ZSP_FACTORY_ALREADY_APPLIED);
 strcpy(a.type,"mag_cal");a.physical=0;a.stream_type=1;assert(zsp_cal_origin(&a)==ZSP_DYNAMIC_CORRECTION);
 a.seen&=~(1u<<21);assert(zsp_cal_origin(&a)==ZSP_UNKNOWN);
 uint8_t req[128];size_t n;assert(!zsp_onchange_request(ZSP_MAG_CAL,&a,(ssc_suid){1,2},req,sizeof(req),&n)&&n==42&&req[26]==2&&req[27]==2);
 assert(zsp_onchange_request(ZSP_GYRO_CAL,&a,(ssc_suid){1,2},req,sizeof(req),&n));a.stream_type=0;assert(zsp_onchange_request(ZSP_MAG_CAL,&a,(ssc_suid){1,2},req,sizeof(req),&n));
 for(unsigned i=0;i<3;i++)assert(!zsp_lookup((enum zsp_kind)i,req,sizeof(req),&n)&&n>20);
 const unsigned expected[]={1,3,2,4};for(unsigned i=0;i<4;i++){uint8_t b[]={8,(uint8_t)i};int32_t state=-9;assert(!zsp_orient_decode(b,2,&state)&&state==(int32_t)i&&zsp_orient_uidevice(state)==expected[i]);}
 uint8_t unknown[]={8,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,1};int32_t state=5;assert(!zsp_orient_decode(unknown,sizeof(unknown),&state)&&state==-1&&!zsp_orient_uidevice(state));
 uint8_t bad[]={8,4};assert(zsp_orient_decode(bad,sizeof(bad),&state));
 puts("PASS HOST pinned1022 fields/presence/origin; rejects donor status3/NaN/partial matrix; realonchange514 envelope and DSP776 enum; no heading/calibration application");return 0;
}
