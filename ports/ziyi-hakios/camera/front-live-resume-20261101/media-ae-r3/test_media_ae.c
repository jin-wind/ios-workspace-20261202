#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "camera_isp.h"
#include "ziyi_front_ae.h"
#include "gd2_controls.h"
#include "native_frames.inc"
#define WHITE 959
#include "baseline_ae.inc"

static struct hakios_camera_frame known_front(void)
{
 struct hakios_camera_frame f={.header_bytes=120,.width=1632,.height=916,.stride=2048,.format=1,.bayer=1,.black=64,
 .sequence=1,.time=1,.exposure_lines=256,.line_ns=5029,.gain=1024,.gain_unity=1024,.gain_max=16384,
 .frame_lines=1654,.frame_lines_min=1654,.frame_lines_max=3308,.margin=20,.sensor=2,.focus=HAKIOS_CAMERA_NO_FOCUS,.reserved={0,17,32,(1654u<<16)|256u,0}};
 memcpy(f.magic,HAKIOS_CAMERA_MAGIC,8);return f;
}
static void blocked(const struct hakios_camera_frame *f)
{
 struct isp i,old;isp_init(&i);i.asked=true;i.asked_lines=1024;i.asked_gain=4096;i.asked_frame_lines=1654;i.digital=2;old=i;
 struct hakios_camera_command c,copy;memset(&c,0xa5,sizeof(c));copy=c;
 assert(!isp_ae(&i,f,NULL,&c)); /* proves guard precedes the old math/stats dereference */
 assert(!memcmp(&i,&old,sizeof(i))&&!memcmp(&c,&copy,sizeof(c)));
}
int main(void)
{
 _Static_assert(sizeof(struct hakios_camera_frame)==120,"public ABI changed");
 assert(!ZIYI_FRONT_APP_ADVERTISE);
 for(unsigned n=0;n<sizeof(native_frames)/sizeof(native_frames[0]);n++){
  assert(!zfa_admitted_frame(&native_frames[n]));blocked(&native_frames[n]);
 }
 struct hakios_camera_frame f=known_front();assert(zfa_admitted_frame(&f));
 const uint32_t rejected[]={0,1,2,4,7,8,11,32,0xffffffff};
 for(unsigned i=0;i<sizeof(rejected)/sizeof(rejected[0]);i++){f.reserved[1]=rejected[i];blocked(&f);}
 f=known_front();f.gain=0;blocked(&f);f=known_front();f.frame_lines=0;blocked(&f);
 f=known_front();f.gain_unity=0;blocked(&f);f=known_front();f.exposure_lines=0;blocked(&f);
 f=known_front();f.gain=1055;blocked(&f);f=known_front();f.reserved[0]=0x54534554;blocked(&f);
 f=known_front();f.magic[0]='X';blocked(&f);f=known_front();f.focus=331;blocked(&f);
 f=known_front();
 for(uint32_t g=1024;g<=16384;g++){
  uint32_t l=256,q=g,fl=0;struct gd2_gain expected;
  assert(!gd2_gain_encode(GD2_MODEL_GD2_SOURCE_STUDY,g,&expected));
  zfa_quantize(&f,&l,&q,&fl);assert(q==expected.actual_q10&&!(q%32)&&fl==1654&&l==256);
 }
 uint32_t l=0,g=UINT32_MAX,fl=UINT32_MAX;zfa_quantize(&f,&l,&g,&fl);assert(l==6&&g==16384&&fl==3308);
 l=UINT32_MAX;g=0;fl=0;zfa_quantize(&f,&l,&g,&fl);assert(l==3288&&g==1024&&fl==3308);
 /* Actual original AE vs actual candidate AE: no rear numeric/state changes. */
 for(unsigned sensor=1;sensor<=3;sensor+=2)for(unsigned n=0;n<256;n++){
  struct hakios_camera_frame b=known_front();b.sensor=sensor;b.margin=sensor==1?48:10;b.frame_lines_min=sensor==1?6772:2612;
  b.frame_lines=b.frame_lines_min;b.frame_lines_max=b.frame_lines_min*2;b.gain=1024+(n%16)*1024;b.exposure_lines=4+n*17;b.reserved[1]=0;
  struct isp a,z;isp_init(&a);a.max_frame_lines=n%3?0:b.frame_lines_min+100;a.asked=n%7==0;a.asked_lines=b.exposure_lines+(n%2);a.asked_gain=b.gain;a.digital=1+(float)(n%4)/4;z=a;
  struct isp_stats st={.mean={n+1,1+(n*17)%400,n+2},.bright=20+(n*13)%800};
  struct hakios_camera_command ac,zc;memset(&ac,0xa5,sizeof(ac));zc=ac;
  bool ar=isp_ae(&a,&b,&st,&ac),zr=baseline_isp_ae(&z,&b,&st,&zc);
  assert(ar==zr&&!memcmp(&a,&z,sizeof(a))&&!memcmp(&ac,&zc,sizeof(ac)));
 }
 if(!ZIYI_FRONT_STOCK_CONTRACT){blocked(&f);}
 else {
  /* Hypothetical future qualified EFFECTIVE headers, not promoted native-v3 data. */
  struct isp i,before,reference;isp_init(&i);before=i;reference=i;f.exposure_lines=1634;f.reserved[3]=(f.frame_lines<<16)|f.exposure_lines;
  struct isp_stats st={.mean={30,30,30},.bright=30};struct hakios_camera_command c,unquantized;
  assert(baseline_isp_ae(&reference,&f,&st,&unquantized));assert(isp_ae(&i,&f,&st,&c));
  struct gd2_gain q;assert(!gd2_gain_encode(GD2_MODEL_GD2_SOURCE_STUDY,unquantized.b,&q));
  assert(c.b==q.actual_q10&&i.asked_gain==c.b&&i.asked_lines==c.a&&i.asked_frame_lines==c.c&&c.c==1654);
  struct gd2_plan plan;struct gd2_request request={c.a,c.b,c.c};assert(!gd2_plan_exposure(GD2_MODEL_GD2_SOURCE_STUDY,&request,&plan)&&!plan.adjustments);
  struct zfa_saved_ae saved=zfa_save(&before);struct isp pending=i;
  assert(!zfa_queue_result(&i,&saved,-1,sizeof(c))&&!memcmp(&i,&before,sizeof(i)));
  i=pending;assert(!zfa_queue_result(&i,&saved,23,sizeof(c))&&!memcmp(&i,&before,sizeof(i)));
  i=pending;assert(zfa_queue_result(&i,&saved,24,sizeof(c))&&!memcmp(&i,&pending,sizeof(i)));
  f.exposure_lines=c.a;f.gain=c.b;f.frame_lines=c.c+1;f.reserved[2]=f.gain/32;f.reserved[3]=(f.frame_lines<<16)|f.exposure_lines;struct isp old=i;memset(&c,0xa5,sizeof(c));
  assert(!isp_ae(&i,&f,&st,&c)&&!memcmp(&i,&old,sizeof(i))); /* FLL must match too */
  f.frame_lines=old.asked_frame_lines;f.reserved[1]=11;blocked(&f); /* readback match still NOT effective */
  f.reserved[1]=17;f.reserved[3]=(f.frame_lines<<16)|f.exposure_lines;st.mean[1]=0.15*WHITE;st.bright=st.mean[1];assert(!isp_ae(&i,&f,&st,&c)&&!i.asked);
 }
 assert(!zfa_wait_expired(false,0,UINT64_MAX,0,0));
 assert(!zfa_wait_expired(true,100,100+57600000-1,625,12));
 assert(zfa_wait_expired(true,100,100+57600000,625,12)); /* 3s fail-stop, not applied */
 assert(zfa_wait_expired(true,100,99,625,12));assert(zfa_wait_expired(true,100,100,0,0));
 printf("HOST PASS actual isp_ae mode=%d: 47 native-derived UNKNOWN fixtures blocked before math, 15361 quantum oracle inputs, 512 exact main/UW regressions, send rollback/FLL wait/liveness; no native effective-header claim\n",ZIYI_FRONT_STOCK_CONTRACT);
 return 0;
}
