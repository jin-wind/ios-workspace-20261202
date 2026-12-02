/* HOST ONLY: gate policy, not native execution. */
#include <assert.h>
#include <stdio.h>
#include "macro_request.h"
int main(void)
{
    struct zmb_request good={.stage=1,.ziyi=1,.hello=1,.seconds=20,
        .pin_trial=7475,.keep_votes=1,.ram_root=true},q;
    unsigned cases=0;
#define CHECK(x) do { assert(x);++cases; } while(0)
    CHECK(zmb_request_allowed(&good));CHECK(!zmb_request_allowed(NULL));
    for(unsigned stage=0;stage<=3;++stage){q=good;q.stage=stage;CHECK(zmb_request_allowed(&q)==(stage==1));}
    q=good;q.stage=UINT32_MAX;CHECK(!zmb_request_allowed(&q));
    q=good;q.pin_trial=7574;CHECK(!zmb_request_allowed(&q));
    q=good;q.keep_votes=0;CHECK(!zmb_request_allowed(&q));
    q=good;q.ram_root=false;CHECK(!zmb_request_allowed(&q));
    q=good;q.hello=0;CHECK(!zmb_request_allowed(&q));
    q=good;q.ziyi=0;CHECK(!zmb_request_allowed(&q));
    q=good;q.started=true;CHECK(!zmb_request_allowed(&q));
    const unsigned seconds[]={0,9,10,20,60,61,330,900};
    for(unsigned i=0;i<sizeof(seconds)/sizeof(seconds[0]);++i) {
        q=good;q.seconds=seconds[i];CHECK(zmb_request_allowed(&q)==(seconds[i]>=10&&seconds[i]<=60));
    }
    for(unsigned i=0;i<sizeof(zmb_conflicts)/sizeof(zmb_conflicts[0]);++i) {
        CHECK(zmb_conflicts[i][0]!=0);q=good;q.conflicts=1;CHECK(!zmb_request_allowed(&q));
    }
    printf("PASS HOST BOOT GATE ONLY: %u checks; stage2/3, concurrent cameras/services/storage reject\n",cases);
    return 0;
}
