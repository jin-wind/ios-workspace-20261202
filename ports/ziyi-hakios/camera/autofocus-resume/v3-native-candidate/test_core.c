/* HOST FAKE I2C/TIME ONLY. No native movement/settling/optical evidence. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ziyi_gt9764.h"
#include "ziyi_af_profile.h"
static const struct zaf_profile profile={
    ZIYI_AF_PROFILE_PROOFS,ZIYI_AF_MIN_CODE,ZIYI_AF_MAX_CODE,
    ZIYI_AF_INFINITY_CODE,ZIYI_AF_MACRO_CODE,ZIYI_AF_COARSE_STEP,
    ZIYI_AF_FINE_STEP,ZIYI_AF_DWELL_US,ZIYI_AF_PROFILE_TEST_REVIEWS,ZIYI_AF_TEST_MAX_MOVES
};
struct fake {
    unsigned n,fail; uint64_t us;
    struct { unsigned reg,value,width; uint64_t us; } r[32];
};
static bool wr(void *ctx,uint8_t slave,const uint8_t *p,unsigned n) {
    struct fake *f=ctx; assert(slave==0x0c && (n==2 || n==3) && f->n<32);
    unsigned i=f->n++;f->r[i].reg=p[0];f->r[i].width=n;
    f->r[i].value=n==3?((unsigned)p[1]<<8)|p[2]:p[1];f->r[i].us=f->us;
    if(n==3) assert(f->r[i].value>=331 && f->r[i].value<=735);
    return f->n!=f->fail;
}
static void wait_us(void *ctx,uint32_t us) { ((struct fake *)ctx)->us+=us; }
static int start(struct zaf_state *s,struct fake *f,const struct zaf_profile *p) {
    struct zaf_io io={f,wr,wait_us};return zaf_open(s,true,true,p,&io);
}
int main(void) {
    assert(!ZIYI_AF_NATIVE_STEP_PROVEN && !ZIYI_AF_NATIVE_SETTLE_PROVEN &&
        !ZIYI_AF_MECHANICAL_LIMITS_PROVEN && !ZIYI_AF_OPTICAL_AF_PROVEN);
    assert(zaf_profile_ok(&profile));
    for(unsigned i=0;i<5;i++) {
        struct zaf_profile p=profile;struct zaf_state s={0};struct fake f={0};
        if(i==0)p.proofs=15; if(i==1)p.test_reviews=0; if(i==2)p.min_code=330;
        if(i==3)p.coarse_step=17; if(i==4)p.dwell_us=9999;
        assert(start(&s,&f,&p)==ENOTSUP && !f.n && !s.started);
    }
    struct zaf_state s={0};struct fake f={0};assert(!start(&s,&f,&profile));
    const unsigned reg[]={2,6,7,3,3},val[]={2,64,5,430,370};
    const uint64_t at[]={0,1000,1100,1200,21200};
    assert(f.n==5 && f.us==31200 && s.position==370);
    for(unsigned i=0;i<5;i++) assert(f.r[i].reg==reg[i] && f.r[i].value==val[i] && f.r[i].us==at[i]);
    assert(zaf_set_focus(&s,330)==ERANGE && zaf_set_focus(&s,736)==ERANGE &&
        zaf_set_focus(&s,387)==ERANGE && f.n==5);
    assert(!zaf_set_focus(&s,386) && !zaf_set_focus(&s,370));
    assert(f.r[6].us-f.r[5].us>=10000 && !zaf_close(&s));
    assert(f.n==10 && f.r[7].value==420 && f.r[8].value==470 && f.r[9].value==512);
    unsigned n=f.n;assert(start(&s,&f,&profile)==EIO && f.n==n); /* no re-init */
    /* Only a few failure points, NOT an exhaustive synthetic evidence campaign. */
    const unsigned fail[]={4,6,8};
    for(unsigned i=0;i<3;i++) {
        s=(struct zaf_state){0};f=(struct fake){.fail=fail[i]};
        int e=start(&s,&f,&profile);
        if(!e)e=zaf_set_focus(&s,386);
        if(!e)e=zaf_set_focus(&s,370);
        if(!e)e=zaf_close(&s);
        assert(e==EIO && s.faulted && !s.active && s.position==ZAF_NO_FOCUS);
        n=f.n;assert(n==fail[i]);
        assert(zaf_close(&s)==EIO && start(&s,&f,&profile)==EIO && zaf_set_focus(&s,370)==EIO && f.n==n);
    }
    /* Synthetic start poses only to check the copied stock parking arithmetic. */
    const unsigned ends[]={331,735};
    for(unsigned i=0;i<2;i++) {
        f=(struct fake){0};s=(struct zaf_state){.profile=profile,.io={&f,wr,wait_us},
            .position=ends[i],.active=true,.started=true};
        assert(!zaf_close(&s) && f.n<=5 && f.r[f.n-1].value==512);
        unsigned prev=ends[i];
        for(unsigned j=0;j<f.n;j++) {
            unsigned v=f.r[j].value;assert((v>prev?v-prev:prev-v)<=50);
            if(j)assert(f.r[j].us-f.r[j-1].us==10000);prev=v;
        }
    }
    f=(struct fake){0};s=(struct zaf_state){0};struct zaf_profile p=profile;p.max_moves=1;
    assert(!start(&s,&f,&p) && !zaf_set_focus(&s,386));n=f.n;
    assert(zaf_set_focus(&s,370)==ENOSPC && f.n==n && !zaf_close(&s));
    puts("HOST PASS: factory/test gates, exact init/park bytes+requested delays, bounds, once-only, budget, NACK latch. Native UNTESTED.");
}
