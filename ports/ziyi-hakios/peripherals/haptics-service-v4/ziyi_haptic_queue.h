/* Pure queue policy, caller holds one short lock. No I/O, allocation or sleeps. */
#ifndef ZIYI_HAPTIC_QUEUE_H
#define ZIYI_HAPTIC_QUEUE_H
#include <stdint.h>
#include <stdbool.h>
#define ZHQ_CAPACITY 4u
#define ZHQ_MAX_AGE_US 250000u
#define ZHQ_QUIET_GAP_US 30000u
#define ZHQ_COOLDOWN_US 100000u
struct zhq_request { uint64_t seq,epoch,stop_seq,created_us; uint8_t gain; };
struct zhq {
    struct zhq_request ring[ZHQ_CAPACITY];
    unsigned head,count;
    bool ready,fault,opened,active,input_active;
    uint64_t epoch,stop_seq,next_seq,onset_seq,last_signal_us,cooldown_until;
    uint64_t active_seq,active_stop_seq;
    uint64_t accepted,coalesced,dropped,started,go_attempts,completed,cancelled,pcm_bytes;
    uint64_t completed_seq,last_duration_us;
    uint32_t last_states,last_error;
};
static inline bool zhq_go_gate(unsigned stage,bool live,bool ram,bool guard,bool already)
{ return stage==5 && live && ram && guard && !already; }
static inline uint8_t zhq_gain(unsigned peak)
{
    /* Original HakiOS gain envelope, scaled to cap0x20 instead of donor0x80. */
    const unsigned top=32,low=20,third=32767/3;
    return (uint8_t)(peak>=third?top:low+(top-low)*peak/third);
}
static inline void zhq_stop(struct zhq *q)
{
    q->stop_seq++; q->epoch++;
    q->dropped+=q->count; q->head=q->count=0; q->input_active=false;
}
static inline bool zhq_open(struct zhq *q)
{
    if(!q->ready || q->fault || q->opened) return false;
    zhq_stop(q); q->opened=true; return true;
}
static inline void zhq_close(struct zhq *q)
{ zhq_stop(q); q->opened=false; }
static inline bool zhq_pcm(struct zhq *q,uint64_t epoch,unsigned peak,uint64_t now,unsigned bytes)
{
    if(!q->ready || q->fault || !q->opened || q->epoch!=epoch) return false;
    q->pcm_bytes+=bytes;
    if(peak<=256) { q->input_active=false; return true; }
    if(q->input_active && now-q->last_signal_us<ZHQ_QUIET_GAP_US) {
        q->coalesced++;
        uint8_t gain=zhq_gain(peak);
        for(unsigned i=0;i<q->count;i++) {
            struct zhq_request *r=&q->ring[(q->head+i)%ZHQ_CAPACITY];
            if(r->seq==q->onset_seq && gain>r->gain) r->gain=gain;
        }
        q->last_signal_us=now; return true; /* never restart or extend an active tap */
    }
    q->input_active=true; q->last_signal_us=now; q->onset_seq=++q->next_seq;
    q->accepted++;
    if(q->count==ZHQ_CAPACITY) { q->head=(q->head+1)%ZHQ_CAPACITY; q->count--; q->dropped++; }
    q->ring[(q->head+q->count)%ZHQ_CAPACITY]=(struct zhq_request){
        .seq=q->onset_seq,.epoch=epoch,.stop_seq=q->stop_seq,.created_us=now,.gain=zhq_gain(peak)};
    q->count++; return true;
}
static inline bool zhq_take(struct zhq *q,uint64_t now,struct zhq_request *r)
{
    if(!q->ready || q->fault || !q->opened || q->active || now<q->cooldown_until) return false;
    while(q->count) {
        *r=q->ring[q->head]; q->head=(q->head+1)%ZHQ_CAPACITY; q->count--;
        if(now-r->created_us>ZHQ_MAX_AGE_US || r->epoch!=q->epoch || r->stop_seq!=q->stop_seq) { q->dropped++; continue; }
        q->active=true; q->active_seq=r->seq; q->active_stop_seq=r->stop_seq; q->started++; return true;
    }
    return false;
}
static inline bool zhq_cancelled(const struct zhq *q,const struct zhq_request *r)
{ return !q->opened || q->epoch!=r->epoch || q->stop_seq!=r->stop_seq; }
static inline void zhq_finish(struct zhq *q,const struct zhq_request *r,uint64_t now,
                             unsigned error,bool stopped,uint32_t states,uint64_t duration_us)
{
    q->active=false; q->last_states=states; q->last_duration_us=duration_us; q->last_error=error;
    q->cooldown_until=now+ZHQ_COOLDOWN_US;
    if(error) { q->fault=true; q->ready=false; zhq_stop(q); }
    else if(stopped) q->cancelled++;
    else { q->completed++; q->completed_seq=r->seq; }
}
#endif
