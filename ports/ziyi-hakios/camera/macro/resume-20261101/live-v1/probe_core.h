/* Adapted from the existing uw-cdev/probe_core.h: bounded cdev IO, not a driver.
 * Two opens, three FULL sensor4 reads per open. No header-only frame consumption.
 * Macro active row equals stride; no padding transformation. Flat/dark pixels are not rejected
 * as an IO failure and are never promoted to optical evidence. */
#ifndef MACRO_LIVE_PROBE_CORE_H
#define MACRO_LIVE_PROBE_CORE_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "hakios.camera.h"
#include "ziyi_macro_live_metadata.h"
#include "ziyi_camdev.h"

enum { FR_GUARD=64, FR_ARENA=4*1024*1024, FR_W=1600, FR_H=1200,
       FR_ROW=2000, FR_STRIDE=2000, FR_SPAN=2400000, FR_ACTIVE=2400000,
       FR_BYTES=120+FR_SPAN, FR_SESSIONS=2, FR_FRAMES=3, FR_ENOTSUP=45 };
struct fr_io { /* the existing UW reader's narrow syscall adapter shape */
    void *ctx;
    int (*open)(void *);
    int (*close)(void *,int);
    long (*read)(void *,int,void *,size_t);
    long (*write)(void *,int,const void *,size_t);
    uint64_t (*millis)(void *);
};
struct fr_half {
    uint64_t pixels,sum;
    uint32_t min,max,hash,zero_rows,a5_rows,userfill_rows;
};
struct fr_stats {
    struct fr_half half[2];
    uint32_t hash,pad_hash,pad_bytes,pad_nonzero;
    uint64_t pixels,sum;
};
struct fr_receipt {
    unsigned session,number; struct hakios_camera_frame h; struct fr_stats stats;
};
static struct fr_receipt fr_receipts[FR_SESSIONS*FR_FRAMES];
static unsigned fr_receipt_count;
_Static_assert(sizeof(struct hakios_camera_frame)==120,"RWFRAME1 ABI");
_Static_assert(sizeof(struct hakios_camera_command)==24,"cdev command ABI");

static bool fr_header_ok(const struct hakios_camera_frame *h)
{
    const uint32_t flags=ZIYI_CAMDEV_META_NOMINAL_LINE_NS |
        ZIYI_CAMDEV_META_GAIN_UNKNOWN | ZIYI_CAMDEV_META_FIXED_EXPOSURE | (1u<<8);
    return !memcmp(h->magic,HAKIOS_CAMERA_MAGIC,8) && h->header_bytes==120 &&
        h->sensor==4 && h->format==1 && h->width==FR_W && h->height==FR_H &&
        h->stride==FR_STRIDE && h->bayer==ZML_BAYER && h->black==ZML_BLACK &&
        h->sequence && h->time && h->focus==HAKIOS_CAMERA_NO_FOCUS &&
        h->line_ns==ZML_NOMINAL_LINE_NS && h->exposure_lines==ZML_STOCK_CIT &&
        h->frame_lines==ZML_FLL && h->frame_lines_min==ZML_FLL &&
        h->frame_lines_max==ZML_FLL && h->margin==ZML_MARGIN &&
        h->exposure_lines<=h->frame_lines-h->margin &&
        h->gain_unity==ZML_GAIN_UNITY && h->gain_max==ZML_GAIN_MAX &&
        h->gain==0 && h->reserved[1]==flags && h->reserved[2]==ZML_STOCK_GAIN_RAW &&
        !h->reserved[0] && !h->reserved[3] && !h->reserved[4];
    /* gain==0 is accepted ONLY with this exact UNKNOWN provenance. It is not
     * compared to gain_unity and is never interpreted as physical zero gain. */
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
            }
        }
        for(unsigned j=FR_ROW;j<FR_STRIDE;j++) {
            s->pad_hash=(s->pad_hash^row[j])*16777619u;
            s->pad_bytes++;s->pad_nonzero+=row[j]!=0;
        }
    }
    return s->pixels==1920000 && s->half[0].pixels==960000 && s->half[1].pixels==960000 &&
        s->pad_bytes==0 && !s->pad_nonzero;
    /* No min<max / nonzero-sum / brightness heuristic. Row sentinels are
     * reported for independent DMA-population review, not optical thresholds. */
}

static bool fr_control_reject(struct fr_io *io,int fd,unsigned session)
{
    const struct hakios_camera_command cmds[]={
        {.command=HAKIOS_CAMERA_EXPOSURE,.a=ZML_STOCK_CIT,.b=ZML_GAIN_UNITY,.c=ZML_FLL},
        {.command=HAKIOS_CAMERA_FOCUS,.a=0},
    };
    for(unsigned i=0;i<2;i++) {
        errno=0;long n=io->write(io->ctx,fd,&cmds[i],sizeof(cmds[i]));int e=errno;
        printf("MACD CONTROL session=%u kind=%s rc=%ld errno=%d expect_ENOTSUP=%u\n",
            session,i?"AF":"AE",n,e,FR_ENOTSUP);
        if(n!=-1 || e!=FR_ENOTSUP) return false; /* never accept a fake queued success */
    }
    return true;
}

static bool fr_phase(struct fr_io *io,int fd,unsigned session,uint8_t *arena,
                     uint64_t *last_done,uint64_t deadline)
{
    struct hakios_camera_command c={.command=HAKIOS_CAMERA_SENSOR,.a=4,.b=~0u};
    if(io->millis(io->ctx)>=deadline || io->write(io->ctx,fd,&c,sizeof(c))!=(long)sizeof(c)) {
        printf("MACD FAIL session=%u select sensor4 errno=%d\n",session,errno);return false;
    }
    if(!fr_control_reject(io,fd,session)) return false;
    uint64_t seq=0,done=*last_done,gaps=0;
    for(unsigned i=0;i<FR_FRAMES;i++) {
        if(io->millis(io->ctx)>=deadline) {puts("MACD FAIL deadline; close, no new session");return false;}
        unsigned fill=(i&1)?0x5a:0xa5;
        memset(arena,0xd3,FR_GUARD);
        memset(arena+FR_GUARD,fill,FR_BYTES);
        memset(arena+FR_GUARD+FR_BYTES,0xd3,FR_GUARD);
        uint64_t began=io->millis(io->ctx);
        errno=0;long n=io->read(io->ctx,fd,arena+FR_GUARD,FR_BYTES);int e=errno;
        uint64_t end=io->millis(io->ctx);
        bool guard=true;
        for(unsigned k=0;k<FR_GUARD;k++)
            guard=guard && arena[k]==0xd3 && arena[FR_GUARD+FR_BYTES+k]==0xd3;
        const struct hakios_camera_frame *h=(const void *)(arena+FR_GUARD);
        bool header=fr_header_ok(h);
        if(n!=FR_BYTES || !guard || !header || h->sequence<=seq || h->time<=done || end<began || end>=deadline) {
            printf("MACD FAIL session=%u n=%u read=%ld header=%u guard=%u seq=%llu prev=%llu ticks=%llu last=%llu errno=%d\n",
                session,i+1,n,header,guard,(unsigned long long)h->sequence,(unsigned long long)seq,
                (unsigned long long)h->time,(unsigned long long)done,e);return false;
        }
        struct fr_stats s;bool pixels=fr_pixels(arena+FR_GUARD+120,FR_SPAN,fill,&s);
        printf("MACD FRAME session=%u n=%u seq=%llu done_ticks=%llu delta_ticks=%llu read_ms=%llu bytes=%ld user_guard=%u\n",
            session,i+1,(unsigned long long)h->sequence,(unsigned long long)h->time,
            (unsigned long long)(done?h->time-done:0),(unsigned long long)(end-began),n,guard);
        printf("MACD META session=%u n=%u flags=%u gain=UNKNOWN rawB6B1B2=0x%06x CIT=%u FLL=%u nominal_line_ns=%u\n",
            session,i+1,h->reserved[1],h->reserved[2],h->exposure_lines,h->frame_lines,h->line_ns);
        for(unsigned k=0;k<2;k++) {
            const struct fr_half *a=&s.half[k];
            printf("MACD HALF session=%u n=%u half=%s rows=600 pixels=%llu sum=%llu min=%u max=%u hash=%08x zero_rows=%u a5_rows=%u userfill_rows=%u\n",
                session,i+1,k?"bottom":"top",(unsigned long long)a->pixels,(unsigned long long)a->sum,
                a->min,a->max,a->hash,a->zero_rows,a->a5_rows,a->userfill_rows);
        }
        printf("MACD DATA session=%u n=%u active=%u span=%u pixels=%llu hash=%08x pad=%u pad_nonzero=%u pad_hash=%08x layout_ok=%u optical=UNQUALIFIED\n",
            session,i+1,FR_ACTIVE,FR_SPAN,(unsigned long long)s.pixels,s.hash,s.pad_bytes,s.pad_nonzero,s.pad_hash,pixels);
        fr_receipts[fr_receipt_count++]=(struct fr_receipt){session,i+1,*h,s};
        if(!pixels) return false;
        if(seq) gaps+=h->sequence-seq-1;
        seq=h->sequence;done=h->time;*last_done=done;
    }
    printf("MACD SESSION_READ_PASS session=%u fullframes=3 last_seq=%llu sequence_gaps=%llu (not panel FPS)\n",
        session,(unsigned long long)seq,(unsigned long long)gaps);
    return true;
}

static int fr_run(struct fr_io *io,uint8_t *arena)
{
    uint64_t began=io->millis(io->ctx),last=0;
    fr_receipt_count=0;
    if(!began || began>UINT64_MAX-30000u) return 1;
    uint64_t deadline=began+30000u;
    for(unsigned session=1;session<=FR_SESSIONS;session++) {
        if(io->millis(io->ctx)>=deadline) return 1;
        int fd=io->open(io->ctx);
        printf("MACD OPEN session=%u fd=%d errno=%d\n",session,fd,fd<0?errno:0);
        if(fd<0) return 1;
        bool ok=fr_phase(io,fd,session,arena,&last,deadline);
        uint64_t close_start=io->millis(io->ctx);
        errno=0;int rc=io->close(io->ctx,fd);int e=errno;
        uint64_t close_end=io->millis(io->ctx);
        printf("MACD CLOSE session=%u rc=%d errno=%d wall_ms=%llu (syscall only; require matching kernel restore/dma_quiet)\n",
            session,rc,rc?e:0,(unsigned long long)(close_end-close_start));
        if(!ok || rc || close_end<close_start || close_end>=deadline) return 1;
    }
    puts("MACD REPLAY_BEGIN bounded_RAM_receipts; repeated summaries, NOT additional reads");
    for(unsigned i=0;i<fr_receipt_count;i++) {
        const struct fr_receipt *r=&fr_receipts[i];const struct fr_stats *s=&r->stats;
        printf("MACD REPLAY session=%u n=%u seq=%llu done_ticks=%llu gain=UNKNOWN rawB6B1B2=0x%06x active=%u span=%u pad=%u pad_nonzero=%u hash=%08x\n",
            r->session,r->number,(unsigned long long)r->h.sequence,(unsigned long long)r->h.time,r->h.reserved[2],
            FR_ACTIVE,FR_SPAN,s->pad_bytes,s->pad_nonzero,s->hash);
        for(unsigned k=0;k<2;k++) printf("MACD REPLAY_HALF session=%u n=%u half=%s pixels=%llu sum=%llu min=%u max=%u hash=%08x a5_rows=%u userfill_rows=%u\n",
            r->session,r->number,k?"bottom":"top",(unsigned long long)s->half[k].pixels,(unsigned long long)s->half[k].sum,
            s->half[k].min,s->half[k].max,s->half[k].hash,s->half[k].a5_rows,s->half[k].userfill_rows);
    }
    puts("MACD REPLAY_END");
    printf("MACD READER_PASS opens=2 closes=2 fullframes=6 wall_ms=%llu; require kernel LEASE/stop+normal return; optical=UNQUALIFIED\n",
        (unsigned long long)(io->millis(io->ctx)-began));
    return 0;
}
#endif
