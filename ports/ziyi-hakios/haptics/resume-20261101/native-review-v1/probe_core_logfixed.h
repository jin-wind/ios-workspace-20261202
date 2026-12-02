#ifndef HAPTIC_ONSET_PROBE_H
#define HAPTIC_ONSET_PROBE_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "ziyi_haptic_abi.h"
/* One four-byte non-silent envelope selects the EXISTING stock-wave1 mapping.
 * It is not a requested PCM waveform, frequency or long-running effect. */
struct hp_io {
 void *ctx;
 int (*open)(void *,bool);
 int (*close)(void *,int);
 long (*write)(void *,int,const void *,size_t);
 int (*status)(void *,int,struct ziyi_haptic_status *);
 int (*stop)(void *,int);
 int (*error)(void *);
 uint64_t (*now_ms)(void *);
 void (*wait_ms)(void *,unsigned);
};
static bool hp_valid(const struct ziyi_haptic_status *s) {
 return s->version==1 && s->size==128 && s->capabilities==ZH_CAP_PCM_TO_STOCK_TAP &&
  s->max_ms==100 && s->gain_cap==0x20 && s->queue_capacity==4 &&
  (s->flags&(ZH_STATUS_READY|ZH_STATUS_OPEN))==(ZH_STATUS_READY|ZH_STATUS_OPEN) &&
  !(s->flags&ZH_STATUS_FAULT) && !(s->flags&~15u);
}
static void hp_print(const char *phase,const struct ziyi_haptic_status *s) {
 printf("HAP1 %s flags=0x%x queued=%u accepted=%llu coalesced=%llu dropped=%llu started=%llu GO=%llu completed=%llu cancelled=%llu bytes=%llu seq=%llu completed_seq=%llu states=0x%x error=%u controller_us=%llu\n",phase,s->flags,s->queued,
  (unsigned long long)s->accepted,(unsigned long long)s->coalesced,(unsigned long long)s->dropped,
  (unsigned long long)s->started,(unsigned long long)s->go_attempts,(unsigned long long)s->completed,
  (unsigned long long)s->cancelled,(unsigned long long)s->pcm_bytes,(unsigned long long)s->last_seq,
  (unsigned long long)s->completed_seq,s->last_states,s->last_error,(unsigned long long)s->last_duration_us);
}
static bool hp_fresh(const struct ziyi_haptic_status *s) {
 return hp_valid(s) && !(s->flags&ZH_STATUS_ACTIVE) && !s->queued && !s->accepted && !s->started &&
  !s->go_attempts && !s->completed && !s->coalesced && !s->dropped && !s->cancelled && !s->pcm_bytes && !s->last_seq && !s->completed_seq;
}
static bool hp_done(const struct ziyi_haptic_status *s) {
 return hp_valid(s) && !(s->flags&ZH_STATUS_ACTIVE) && !s->queued && s->accepted==1 && s->started==1 &&
  s->go_attempts==1 && s->completed==1 && !s->coalesced && !s->dropped && !s->cancelled && s->pcm_bytes==4 &&
  s->last_seq==1 && s->completed_seq==1 && !s->last_error && s->last_duration_us>0 && s->last_duration_us<=100000 &&
  (s->last_states&1u) && (s->last_states&~((1u<<10)|1u)); /* actual active state AND standby */
}
static int hp_run(const struct hp_io *io) {
 int fd=-1,rc=1;bool validated=false,wrote=false;const char *phase="clock";
 struct ziyi_haptic_status s={0};uint64_t begin=io->now_ms(io->ctx);
 if(begin==UINT64_MAX)goto out;
 phase="open";
 for(unsigned i=0;i<200;i++) {
  fd=io->open(io->ctx,true);if(fd>=0)break;
  int e=io->error(io->ctx);if(e!=2 && e!=6)goto out; /* ENOENT/ENXIO during publication only; never seize EBUSY */
  io->wait_ms(io->ctx,100);
  uint64_t now=io->now_ms(io->ctx);if(now<begin || now-begin>=20000)goto out;
 }
 if(fd<0)goto out;
 phase="initial-status";if(io->status(io->ctx,fd,&s)||!hp_fresh(&s))goto out;
 validated=true;hp_print("BEFORE_NO_BOOT_GO",&s);
 const int16_t onset[2]={16384,-16384};
 phase="single-onset-write";wrote=true;
 long n=io->write(io->ctx,fd,onset,sizeof(onset));
 printf("HAP1 ONSET write_bytes=%ld expected4; one write only, stock-wave1/gain0x20, no retry\n",n);
 if(n!=(long)sizeof(onset))goto out; /* short/EINTR is uncertain; NEVER resubmit */
 phase="controller-completion";
 for(unsigned i=0;i<200;i++) {
  if(io->status(io->ctx,fd,&s)||!hp_valid(&s)||s.last_error||s.go_attempts>1||s.accepted>1)goto out;
  if(hp_done(&s))break;
  io->wait_ms(io->ctx,5);
  uint64_t now=io->now_ms(io->ctx);if(now<begin||now-begin>=25000)goto out;
 }
 if(!hp_done(&s))goto out;hp_print("ONE_CONTROLLER_COMPLETED",&s);
 phase="stop-drain";if(io->stop(io->ctx,fd))goto out;
 for(unsigned i=0;i<40;i++) {
  if(io->status(io->ctx,fd,&s)||!hp_valid(&s))goto out;
  if(!(s.flags&ZH_STATUS_ACTIVE)&&!s.queued)break;
  io->wait_ms(io->ctx,5);
 }
 if(!hp_done(&s))goto out;hp_print("STOP_DRAINED",&s);
 phase="close";{int c=io->close(io->ctx,fd);fd=-1;printf("HAP1 CLOSE rc=%d; completion already observed, syscall alone is not hardware proof\n",c);if(c)goto out;}
 io->wait_ms(io->ctx,250);
 phase="readonly-reopen";fd=io->open(io->ctx,false);if(fd<0)goto out;
 phase="postclose-status";
 if(io->status(io->ctx,fd,&s)||!hp_done(&s))goto out;
 io->wait_ms(io->ctx,250);
 if(io->status(io->ctx,fd,&s)||!hp_done(&s))goto out;
 hp_print("POSTCLOSE_NO_EXTRA_GO",&s);
 phase="readonly-close";{int c=io->close(io->ctx,fd);fd=-1;printf("HAP1 READONLY_CLOSE rc=%d writes=0\n",c);if(c)goto out;}
 rc=0;
out:
 if(fd>=0) {if(validated)(void)io->stop(io->ctx,fd);int c=io->close(io->ctx,fd);printf("HAP1 FAILURE_CLOSE rc=%d\n",c);}
 if(rc){io->wait_ms(io->ctx,150);printf("HAP1 FAIL phase=%s errno=%d onset_attempted=%u no_retry=1\n",phase,io->error(io->ctx),wrote);}
 printf("HAP1 RESULT %s; cdev/controller only; physical_felt=UNKNOWN CoreHaptics=UNTESTED reset_ownership=NOT_RESTORED\n",rc?"FAIL":"PASS");
 return rc;
}
#endif
