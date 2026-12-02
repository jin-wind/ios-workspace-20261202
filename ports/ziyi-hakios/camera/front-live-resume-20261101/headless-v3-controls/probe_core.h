/* Bounded manual GD2 qualification, no App or AE loop. Reuses v1 RAW oracle.
 * All header control fields are READBACK ONLY, never effective-frame claims. */
#ifndef FRONT_CONTROL_PROBE_H
#define FRONT_CONTROL_PROBE_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "hakios.camera.h"
#include "ziyi_camdev.h"
#include "ziyi_front_live_metadata.h"
enum { FR_GUARD=64,FR_ARENA=4*1024*1024,FR_W=1632,FR_H=916,FR_ROW=2040,
       FR_STRIDE=2048,FR_SPAN=1875968,FR_ACTIVE=1868640,FR_BYTES=120+FR_SPAN,
       FR_ENOTSUP=45,FR_ERANGE=34,FC_MAX_RECORDS=64 };
struct fr_io {void *ctx;int(*open)(void*);int(*close)(void*,int);
 long(*read)(void*,int,void*,size_t);long(*write)(void*,int,const void*,size_t);uint64_t(*millis)(void*);};
struct fr_half {uint64_t pixels,sum;uint32_t min,max,hash,zero_rows,a5_rows,userfill_rows;};
struct fr_stats {struct fr_half half[2];uint32_t hash,pad_hash,pad_bytes,pad_nonzero;uint64_t pixels,sum;int64_t signal_sum;};
struct fc_step {const char *name;uint32_t cit,fll,q10,code,epoch,samples;bool write;};
static const struct fc_step fc_steps[]={
 {"BASE_STOCK",256,1654,1024,32,0,3,false},
 {"CIT4_STUDY",1024,1654,1024,32,1,6,true},
 {"BASE_AFTER_CIT",256,1654,1024,32,2,4,true},
 {"GAIN4_STUDY",256,1654,4096,128,3,6,true},
 {"BASE_AFTER_GAIN",256,1654,1024,32,4,4,true},
 {"FLL2_STUDY",256,3308,1024,32,5,6,true},
 {"BASE_FINAL",256,1654,1024,32,6,4,true},
 {"BASE_REOPEN",256,1654,1024,32,0,3,false},
};
struct fc_record {unsigned phase,match;struct hakios_camera_frame h;struct fr_stats stats;};
static struct fc_record fc_records[FC_MAX_RECORDS];static unsigned fc_records_n;
static struct {uint64_t pixels,sum;int64_t signal;unsigned frames;} fc_summary[8];
_Static_assert(sizeof(struct hakios_camera_frame)==120,"frame ABI");
_Static_assert(sizeof(struct hakios_camera_command)==24,"command ABI");
static bool fc_header_ok(const struct hakios_camera_frame *h)
{
 const uint32_t flags=ZIYI_CAMDEV_META_NOMINAL_LINE_NS|ZIYI_CAMDEV_META_GAIN_UNKNOWN|ZIYI_CAMDEV_META_CONTROL_READBACK_ONLY;
 uint32_t cit=h->reserved[3]&65535u,fll=h->reserved[3]>>16;
 return !memcmp(h->magic,HAKIOS_CAMERA_MAGIC,8)&&h->header_bytes==120&&h->format==1&&h->sensor==2&&
 h->width==FR_W&&h->height==FR_H&&h->stride==FR_STRIDE&&h->bayer==ZFL_BAYER&&h->black==64&&
 h->sequence&&h->time&&h->focus==HAKIOS_CAMERA_NO_FOCUS&&h->line_ns==ZFL_NOMINAL_LINE_NS&&
 h->gain_unity==1024&&h->gain_max==16384&&h->frame_lines_min==1654&&h->frame_lines_max==3308&&h->margin==20&&
 !h->gain&&!h->exposure_lines&&!h->frame_lines&&!h->reserved[0]&&h->reserved[1]==flags&&
 h->reserved[2]>=32&&h->reserved[2]<=512&&cit>=6&&fll>=1654&&fll<=3308&&cit<=fll-20;
}
static bool fr_pixels(const uint8_t *raw,size_t n,unsigned fill,struct fr_stats *s)
{
    memset(s,0,sizeof(*s));
    if(n!=FR_SPAN) return false;
    s->hash=s->pad_hash=2166136261u;
    for(unsigned h=0;h<2;h++) { s->half[h].min=1023; s->half[h].hash=2166136261u; }
    for(unsigned y=0;y<FR_H;y++) {
        const uint8_t *row=raw+(size_t)y*FR_STRIDE;
        struct fr_half *half=&s->half[y>=FR_H/2];
        unsigned nz=0,na5=0,nfill=0;
        for(unsigned j=0;j<FR_ROW;j++) {
            nz+=row[j]!=0;na5+=row[j]!=0xa5;nfill+=row[j]!=fill;
            s->hash=(s->hash^row[j])*16777619u;
            half->hash=(half->hash^row[j])*16777619u;
        }
        half->zero_rows+=!nz;half->a5_rows+=!na5;half->userfill_rows+=!nfill;
        for(unsigned x=0;x<FR_W;x+=4) {
            const uint8_t *g=row+x/4*5;
            for(unsigned k=0;k<4;k++) {
                uint32_t v=((uint32_t)g[k]<<2)|((g[4]>>(2*k))&3u);
                if(v<half->min) half->min=v;
                if(v>half->max) half->max=v;
                half->pixels++;half->sum+=v;s->pixels++;s->sum+=v;
                s->signal_sum+=(int64_t)v-ZFL_BLACK;
            }
        }
        for(unsigned j=FR_ROW;j<FR_STRIDE;j++) {
            s->pad_hash=(s->pad_hash^row[j])*16777619u;
            s->pad_bytes++;s->pad_nonzero+=row[j]!=0;
        }
    }
    return s->pixels==1494912 && s->half[0].pixels==747456 && s->half[1].pixels==747456 &&
        s->pad_bytes==7328 && !s->pad_nonzero;
    /* No min<max / nonzero-sum / brightness heuristic. Row sentinels are
     * reported for independent DMA-population review, not optical thresholds. */
}
static bool fc_reject(struct fr_io *io,int fd,bool quantum)
{
 struct hakios_camera_command c={.command=quantum?HAKIOS_CAMERA_EXPOSURE:HAKIOS_CAMERA_FOCUS,
  .a=quantum?256:0,.b=quantum?1025:0,.c=quantum?1654:0};
 errno=0;long n=io->write(io->ctx,fd,&c,sizeof(c));int e=errno;
 printf("FRCTRL REJECT kind=%s rc=%ld errno=%d expected=%d (no accepted mutation)\n",
  quantum?"UNQUANTIZED_Q10":"AF",n,e,quantum?FR_ERANGE:FR_ENOTSUP);
 return n==-1&&e==(quantum?FR_ERANGE:FR_ENOTSUP);
}
static bool fc_phase(struct fr_io *io,int fd,unsigned phase,uint8_t *arena,uint64_t *seq,uint64_t *done,uint64_t deadline)
{
 const struct fc_step *p=&fc_steps[phase];
 if(p->write){
  struct hakios_camera_command c={.command=HAKIOS_CAMERA_EXPOSURE,.a=p->cit,.b=p->q10,.c=p->fll};
  errno=0;long n=io->write(io->ctx,fd,&c,sizeof(c));
  printf("FRCTRL COMMAND phase=%u name=%s bytes=%ld errno=%d request_CIT=%u FLL=%u Q10=%u nominal_code=0x%04x expected_epoch=%u QUEUED_NOT_APPLIED\n",
   phase,p->name,n,n<0?errno:0,p->cit,p->fll,p->q10,p->code,p->epoch);
  if(n!=(long)sizeof(c))return false;
 }
 unsigned matched=0;
 for(unsigned k=0;k<p->samples+4&&matched<p->samples;k++){
  if(io->millis(io->ctx)>=deadline||fc_records_n==FC_MAX_RECORDS)return false;
  unsigned fill=k&1?0x5a:0xa5;
  memset(arena,0xd3,FR_GUARD);memset(arena+FR_GUARD,fill,FR_BYTES);memset(arena+FR_GUARD+FR_BYTES,0xd3,FR_GUARD);
  errno=0;long n=io->read(io->ctx,fd,arena+FR_GUARD,FR_BYTES);int e=errno;
  const struct hakios_camera_frame *h=(const void*)(arena+FR_GUARD);
  bool guard=true;for(unsigned j=0;j<FR_GUARD;j++)guard=guard&&arena[j]==0xd3&&arena[FR_GUARD+FR_BYTES+j]==0xd3;
  if(n!=FR_BYTES||!guard||!fc_header_ok(h)||h->sequence<=*seq||h->time<=*done){
   printf("FRCTRL FAIL phase=%u read=%ld header=%u guard=%u seq=%llu previous=%llu errno=%d\n",
    phase,n,fc_header_ok(h),guard,(unsigned long long)h->sequence,(unsigned long long)*seq,e);return false;
  }
  uint32_t epoch=h->reserved[4],cit=h->reserved[3]&65535u,fll=h->reserved[3]>>16;
  if(epoch>p->epoch || (!p->write&&epoch!=p->epoch) || (p->write&&epoch+1<p->epoch))return false;
  bool match=epoch==p->epoch;
  if(match&&(cit!=p->cit||fll!=p->fll||h->reserved[2]!=p->code))return false;
  struct fr_stats s;bool valid=fr_pixels(arena+FR_GUARD+120,FR_SPAN,fill,&s);
  printf("FRCTRL FRAME phase=%u sample=%u seq=%llu ticks=%llu epoch=%u rb_match=%u CIT_rb=%u FLL_rb=%u raw0204=0x%04x flags=%u physical_APPLIED=UNKNOWN user_guard=%u\n",
   phase,k+1,(unsigned long long)h->sequence,(unsigned long long)h->time,epoch,match,cit,fll,h->reserved[2],h->reserved[1],guard);
  printf("FRCTRL RAW phase=%u sample=%u pixels=%llu sum=%llu mean_x1000=%llu black_sub_x1000=%lld hash=%08x pad_nonzero=%u layout=%u optical=UNQUALIFIED\n",
   phase,k+1,(unsigned long long)s.pixels,(unsigned long long)s.sum,(unsigned long long)(s.sum*1000/s.pixels),
   (long long)(s.signal_sum*1000/(int64_t)s.pixels),s.hash,s.pad_nonzero,valid);
  for(unsigned j=0;j<2;j++)printf("FRCTRL HALF phase=%u sample=%u half=%s pixels=%llu sum=%llu min=%u max=%u hash=%08x zero_rows=%u a5_rows=%u fill_rows=%u\n",
   phase,k+1,j?"bottom":"top",(unsigned long long)s.half[j].pixels,(unsigned long long)s.half[j].sum,
   s.half[j].min,s.half[j].max,s.half[j].hash,s.half[j].zero_rows,s.half[j].a5_rows,s.half[j].userfill_rows);
  fc_records[fc_records_n++]=(struct fc_record){phase,match,*h,s};
  if(!valid)return false;
  if(match){matched++;fc_summary[phase].frames++;fc_summary[phase].pixels+=s.pixels;fc_summary[phase].sum+=s.sum;fc_summary[phase].signal+=s.signal_sum;}
  *seq=h->sequence;*done=h->time;
 }
 printf("FRCTRL PHASE phase=%u name=%s register_epoch_samples=%u expected=%u effective_delay=UNMEASURED module_declared_frames=2\n",phase,p->name,matched,p->samples);
 return matched==p->samples;
}
static void fc_replay(void)
{
 puts("FRCTRL REPLAY_BEGIN same RAM receipts, NOT new reads; all physical_APPLIED remain UNKNOWN");
 for(unsigned i=0;i<fc_records_n;i++){
  const struct fc_record *r=&fc_records[i];const struct fr_stats *s=&r->stats;
  printf("FRCTRL REPLAY phase=%u seq=%llu ticks=%llu epoch=%u match=%u CIT_rb=%u FLL_rb=%u code=0x%04x raw_mean_x1000=%llu black_sub_x1000=%lld hash=%08x pad_nonzero=%u\n",
   r->phase,(unsigned long long)r->h.sequence,(unsigned long long)r->h.time,r->h.reserved[4],r->match,
   r->h.reserved[3]&65535u,r->h.reserved[3]>>16,r->h.reserved[2],(unsigned long long)(s->sum*1000/s->pixels),
   (long long)(s->signal_sum*1000/(int64_t)s->pixels),s->hash,s->pad_nonzero);
 }
 for(unsigned i=0;i<8;i++)if(fc_summary[i].pixels)printf("FRCTRL SUMMARY phase=%u name=%s frames=%u raw_mean_x1000=%llu black_sub_x1000=%lld register_samples_NOT_confirmed_effective\n",
  i,fc_steps[i].name,fc_summary[i].frames,(unsigned long long)(fc_summary[i].sum*1000/fc_summary[i].pixels),
  (long long)(fc_summary[i].signal*1000/(int64_t)fc_summary[i].pixels));
 /* Baselines bracket each individual-variable experiment; do not manufacture
  * PASS from a noisy/dark denominator or assume a 4x optical response. */
 for(unsigned i=1;i<=5;i+=2){
  if(!fc_summary[i-1].pixels||!fc_summary[i].pixels||!fc_summary[i+1].pixels)continue;
  int64_t before=fc_summary[i-1].signal*1000/(int64_t)fc_summary[i-1].pixels;
  int64_t after=fc_summary[i+1].signal*1000/(int64_t)fc_summary[i+1].pixels;
  int64_t target=fc_summary[i].signal*1000/(int64_t)fc_summary[i].pixels;
  printf("FRCTRL RESPONSE phase=%u name=%s baseline_before_x1000=%lld study_x1000=%lld baseline_after_x1000=%lld optical_mapping=UNQUALIFIED\n",
   i,fc_steps[i].name,(long long)before,(long long)target,(long long)after);
 }
 puts("FRCTRL REPLAY_END");
}
static int fc_run(struct fr_io *io,uint8_t *arena)
{
 fc_records_n=0;memset(fc_summary,0,sizeof(fc_summary));
 uint64_t began=io->millis(io->ctx),last=0;int result=1;
 if(!began||began>UINT64_MAX-30000u)return 1;uint64_t deadline=began+30000u;
 for(unsigned session=1;session<=2;session++){
  if(io->millis(io->ctx)>=deadline)goto out;
  int fd=io->open(io->ctx);printf("FRCTRL OPEN session=%u fd=%d\n",session,fd);if(fd<0)goto out;
  struct hakios_camera_command select={.command=HAKIOS_CAMERA_SENSOR,.a=2,.b=~0u};
  bool ok=io->write(io->ctx,fd,&select,sizeof(select))==(long)sizeof(select)&&fc_reject(io,fd,false);
  uint64_t seq=0;
  if(ok && session==1){
   for(unsigned phase=0;phase<7&&ok;phase++){
    if(phase==1)ok=fc_reject(io,fd,true); /* ERANGE before queuing Q10=1025 */
    if(ok)ok=fc_phase(io,fd,phase,arena,&seq,&last,deadline);
   }
  }else if(ok)ok=fc_phase(io,fd,7,arena,&seq,&last,deadline);
  uint64_t cs=io->millis(io->ctx);errno=0;int rc=io->close(io->ctx,fd);uint64_t ce=io->millis(io->ctx);
  printf("FRCTRL CLOSE session=%u rc=%d errno=%d ms=%llu require_kernel_baseline_register_restore_and_power_cleanup\n",
   session,rc,rc?errno:0,(unsigned long long)(ce-cs));
  if(!ok||rc||ce<cs||ce>=deadline)goto out;
 }
 result=0;
out:
 fc_replay();
 printf("FRCTRL RESULT register_io_reader=%s reads=%u optical_gain_mapping=UNQUALIFIED effective_delay=UNMEASURED AE=NOT_IMPLEMENTED\n",
  result?"FAIL":"PASS",fc_records_n);
 return result;
}
#endif
