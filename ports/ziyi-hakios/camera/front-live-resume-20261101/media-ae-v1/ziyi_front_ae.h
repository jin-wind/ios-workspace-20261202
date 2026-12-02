/* GD2 media integration contract, NOT a qualification switch based on elapsed
 * frames. Native controls-v3 proves register IO/reversible dark RAW response. Its
 * UNKNOWN/readback-only frames remain ineligible; new kernel flag16 explicitly
 * marks the MAIN-authorized conservative stock guard, not measured latency.
 * gain quantum: Hooke's pinned GD2 gain2reg/Q10 model, floor(q10/32)*32.
 */
#ifndef ZIYI_FRONT_AE_H
#define ZIYI_FRONT_AE_H
#include "camera_isp.h"
#include <sys/types.h>
#include <string.h>

/* Default build stays OFF; the separately labelled App candidate explicitly
 * enables the conservative stock contract. This is not optical qualification. */
#ifndef ZIYI_FRONT_STOCK_CONTRACT
#define ZIYI_FRONT_STOCK_CONTRACT 0
#endif
#ifndef ZIYI_FRONT_APP_ADVERTISE
#define ZIYI_FRONT_APP_ADVERTISE 0
#endif
#define ZFA_GAIN_Q10_QUANTUM 32u
#define ZFA_PENDING_BUDGET_NS UINT64_C(3000000000) /* fail-stop budget, NEVER an applied-frame timer */
#define ZFA_META_NOMINAL_LINE_NS 1u
#define ZFA_META_GAIN_UNKNOWN 2u
#define ZFA_META_FIXED_EXPOSURE 4u
#define ZFA_META_READBACK_ONLY 8u
#define ZFA_META_STOCK_DELAY_GUARDED 16u

static inline bool zfa_admitted_frame(const struct hakios_camera_frame *f)
{
    /* Do not recover "effective" values from reserved[2..4] (register
     * readback and transaction epoch). Only the explicit guarded kernel frame fields
     * can satisfy this operational stock contract. Unknown flags fail closed. */
    return f && !memcmp(f->magic,HAKIOS_CAMERA_MAGIC,8) && f->sensor==2 && f->header_bytes==120 && f->format==1 &&
        f->width==1632 && f->height==916 && f->stride==2048 && f->bayer==1 && f->black==64 &&
        f->sequence && f->time && f->focus==HAKIOS_CAMERA_NO_FOCUS && !f->reserved[0] && (f->reserved[1]&ZFA_META_STOCK_DELAY_GUARDED) && !(f->reserved[1]&~(ZFA_META_NOMINAL_LINE_NS|ZFA_META_STOCK_DELAY_GUARDED)) &&
        f->gain_unity==1024 && f->gain_max>=1024 && f->gain_max<=16384 &&
        f->gain>=1024 && f->gain<=f->gain_max && !(f->gain%ZFA_GAIN_Q10_QUANTUM) &&
        f->line_ns && f->margin==20 && f->frame_lines_min==1654 &&
        f->frame_lines_max>=f->frame_lines_min && f->frame_lines_max<=65535 &&
        f->frame_lines>=f->frame_lines_min && f->frame_lines<=f->frame_lines_max &&
        f->exposure_lines>=6 && f->exposure_lines<=f->frame_lines-f->margin &&
        f->reserved[2]==f->gain/32u && f->reserved[3]==((f->frame_lines<<16)|f->exposure_lines);
}
static inline bool zfa_media_ready(const struct hakios_camera_frame *f)
{
    return ZIYI_FRONT_STOCK_CONTRACT && zfa_admitted_frame(f);
}
static inline bool zfa_matches(const struct isp *isp,const struct hakios_camera_frame *f)
{
    return f->exposure_lines==isp->asked_lines && f->gain==isp->asked_gain &&
        f->frame_lines==isp->asked_frame_lines;
}
static inline void zfa_quantize(const struct hakios_camera_frame *f,uint32_t *lines,uint32_t *gain,uint32_t *fll)
{
    /* Called only after admitted-frame validation. Normalize the command AND
     * the tuple the old AE waits for; never send1055 and wait forever for1055
     * when the source-derived sensor encoding yields1024. */
    uint32_t g=*gain<1024?1024:*gain>f->gain_max?f->gain_max:*gain;
    g=g/ZFA_GAIN_Q10_QUANTUM*ZFA_GAIN_Q10_QUANTUM;
    uint32_t l=*lines<6?6:*lines>f->frame_lines_max-f->margin?f->frame_lines_max-f->margin:*lines;
    uint32_t fl=*fll;
    if(!fl) fl=l+f->margin>f->frame_lines_min?l+f->margin:f->frame_lines_min;
    fl=fl<f->frame_lines_min?f->frame_lines_min:fl>f->frame_lines_max?f->frame_lines_max:fl;
    if(l>fl-f->margin) l=fl-f->margin;
    *lines=l;*gain=g;*fll=fl; /* explicit FLL, not auto0 in the pending comparison */
}
struct zfa_saved_ae {
    float digital;
    uint32_t lines,gain,fll;
    bool asked;
};
static inline struct zfa_saved_ae zfa_save(const struct isp *i)
{
    return (struct zfa_saved_ae){i->digital,i->asked_lines,i->asked_gain,i->asked_frame_lines,i->asked};
}
static inline bool zfa_queue_result(struct isp *i,const struct zfa_saved_ae *old,ssize_t sent,size_t wanted)
{
    if(sent==(ssize_t)wanted) return true; /* queued only, NOT register/effective acknowledgement */
    i->digital=old->digital;i->asked_lines=old->lines;i->asked_gain=old->gain;
    i->asked_frame_lines=old->fll;i->asked=old->asked;
    return false;
}
static inline bool zfa_wait_expired(bool pending,uint64_t start,uint64_t now,uint32_t numer,uint32_t denom)
{
    if(!pending) return false;
    if(!numer || !denom || now<start) return true;
    /* 3e9 * UINT32_MAX + UINT32_MAX fits uint64. Timeout only closes/stops;
     * it never clears UNKNOWN, modifies the frame, or says "applied". */
    uint64_t ticks=(ZFA_PENDING_BUDGET_NS*denom+numer-1)/numer;
    return now-start>=ticks;
}
#endif
