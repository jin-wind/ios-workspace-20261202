/* Host-only policy and generation-race tests; hardware/timer delivery remains native. */
#include "ziyi_haptic_queue.h"
#include "ziyi_haptic_guard.h"
#include "ziyi_haptic_abi.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <pthread.h>

static unsigned checks;
#define CHECK(x) do { checks++; assert(x); } while(0)
static struct zhq fresh(void) { struct zhq q={0}; q.ready=true; return q; }
struct race { uint64_t *state; uint64_t token; unsigned won; };
static void *claim(void *p) { struct race *r=p; r->won=zhg_claim(r->state,r->token); return NULL; }
int main(void)
{
    CHECK(sizeof(struct ziyi_haptic_status)==128);
    for(unsigned peak=0;peak<=32768;peak++) CHECK(zhq_gain(peak)>=20 && zhq_gain(peak)<=32);
    for(unsigned s=0;s<8;s++) for(unsigned b=0;b<16;b++)
        CHECK(zhq_go_gate(s,b&1,b&2,b&4,b&8)==(s==5 && b==7));
    struct zhq q=fresh(); struct zhq_request r;
    CHECK(!zhq_take(&q,0,&r)); CHECK(zhq_open(&q)); CHECK(!zhq_open(&q));
    uint64_t epoch=q.epoch;
    CHECK(zhq_pcm(&q,epoch,0,0,960)); CHECK(q.accepted==0);
    CHECK(zhq_pcm(&q,epoch,1000,100,960));
    for(unsigned i=1;i<=1000;i++) CHECK(zhq_pcm(&q,epoch,30000,100+i*1000,960));
    CHECK(q.accepted==1 && q.count==1 && q.coalesced==1000 && q.ring[q.head].gain==32);
    CHECK(!zhq_take(&q,1000100,&r)); CHECK(q.dropped==1); /* ancient continuous envelope is not replayed */
    CHECK(zhq_pcm(&q,epoch,0,1000200,960)); CHECK(zhq_pcm(&q,epoch,32000,1000300,960));
    CHECK(zhq_take(&q,1000400,&r)); CHECK(q.active && !zhq_take(&q,1000500,&r));
    uint64_t seq=r.seq,created=r.created_us;
    for(unsigned i=1;i<=20;i++) CHECK(zhq_pcm(&q,epoch,32768,1000400+i*1000,960));
    CHECK(q.accepted==2 && q.count==0 && r.seq==seq && r.created_us==created);
    zhq_finish(&q,&r,1060000,0,false,0x881,56000);
    CHECK(q.completed==1 && q.completed_seq==seq && !q.active);
    CHECK(zhq_pcm(&q,epoch,0,1060100,960)); CHECK(zhq_pcm(&q,epoch,1000,1060200,960));
    CHECK(!zhq_take(&q,1159999,&r)); CHECK(zhq_take(&q,1160000,&r));
    zhq_stop(&q); CHECK(zhq_cancelled(&q,&r)); CHECK(!zhq_pcm(&q,epoch,32000,1160100,960));
    zhq_finish(&q,&r,1160200,0,true,0x81,200);
    CHECK(q.cancelled==1 && q.completed==1 && !q.fault);
    epoch=q.epoch; CHECK(zhq_pcm(&q,epoch,32000,1160300,960));
    zhq_close(&q); CHECK(q.count==0 && !q.opened);
    CHECK(!zhq_pcm(&q,epoch,32000,1160400,960)); CHECK(zhq_open(&q)); CHECK(q.epoch!=epoch);
    /* Bounded queue replaces oldest, never grows or loops when flooded. */
    q=fresh(); CHECK(zhq_open(&q)); epoch=q.epoch;
    for(unsigned i=0;i<10000;i++) {
        CHECK(zhq_pcm(&q,epoch,0,i*2,2)); CHECK(zhq_pcm(&q,epoch,32768,i*2+1,2)); CHECK(q.count<=4);
    }
    CHECK(q.count==4 && q.accepted==10000 && q.dropped==9996);
    CHECK(zhq_take(&q,20000,&r)); CHECK(r.seq==9997);
    zhq_close(&q); CHECK(zhq_cancelled(&q,&r)); CHECK(zhq_open(&q));
    CHECK(zhq_cancelled(&q,&r)); /* reopening cannot rescue the old owner's request */
    zhq_finish(&q,&r,20001,1,false,7,10);
    CHECK(q.fault && !q.ready && q.count==0 && !zhq_pcm(&q,q.epoch,30000,20002,2));
    zhq_close(&q); CHECK(!zhq_open(&q));
    /* Both ordering outcomes: cancel wins -> stale timer cannot touch new token;
     * timer wins -> normal disarm fails, and caller MUST fault rather than rearm. */
    for(uint64_t n=1;n<10000;n++) {
        uint64_t old=(n<<1)|1,newer=((n+1)<<1)|1,state=old;
        CHECK(zhg_claim(&state,old)); CHECK(!zhg_claim(&state,old));
        __atomic_store_n(&state,newer,__ATOMIC_RELEASE);
        CHECK(!zhg_claim(&state,old) && state==newer); CHECK(zhg_claim(&state,newer));
    }
    for(unsigned i=0;i<400;i++) {
        uint64_t state=3; struct race a={&state,3,0},b={&state,3,0}; pthread_t x,y;
        CHECK(!pthread_create(&x,NULL,claim,&a)); CHECK(!pthread_create(&y,NULL,claim,&b));
        CHECK(!pthread_join(x,NULL)); CHECK(!pthread_join(y,NULL));
        CHECK(a.won+b.won==1 && state==2);
    }
    printf("PASS %u assertions: PCM coalescing/age/cooldown, exclusive epoch STOP/close, fixed queue, per-request GO gate, timer-token races; HOST ONLY\n",checks);
    return 0;
}
