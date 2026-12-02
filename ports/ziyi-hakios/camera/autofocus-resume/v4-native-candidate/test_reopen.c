/* HOST fake I2C/time only; targeted lifecycle checks, not optical evidence. */
#include <assert.h>
#include <stdio.h>
#include "ziyi_gt9764.h"
#include "ziyi_af_profile.h"
static const struct zaf_profile profile={
    ZIYI_AF_PROFILE_PROOFS,ZIYI_AF_MIN_CODE,ZIYI_AF_MAX_CODE,
    ZIYI_AF_INFINITY_CODE,ZIYI_AF_MACRO_CODE,ZIYI_AF_COARSE_STEP,
    ZIYI_AF_FINE_STEP,ZIYI_AF_DWELL_US,ZIYI_AF_PROFILE_TEST_REVIEWS,ZIYI_AF_TEST_MAX_MOVES
};
struct fake { unsigned n,fail; uint64_t us; struct { unsigned reg,value; uint64_t us; } row[48]; };
static bool wr(void *ctx,uint8_t slave,const uint8_t *b,unsigned n) {
    struct fake *f=ctx;assert(slave==0x0c && (n==2 || n==3) && f->n<48);
    unsigned v=n==3?((unsigned)b[1]<<8)|b[2]:b[1];
    if(n==3)assert(b[0]==3 && v>=331 && v<=735);
    f->row[f->n].reg=b[0];f->row[f->n].value=v;f->row[f->n].us=f->us;
    return ++f->n!=f->fail;
}
static void wait_us(void *ctx,uint32_t us) { ((struct fake *)ctx)->us+=us; }
static int start(struct zaf_state *s,struct fake *f) {
    const struct zaf_io io={f,wr,wait_us};return zaf_open(s,true,true,&profile,&io);
}
static int smoke(struct zaf_state *s,struct fake *f) {
    int e=start(s,f);
    if(!e)e=zaf_set_focus(s,386);
    if(!e)e=zaf_set_focus(s,370);
    if(!e)e=zaf_close(s);
    return e;
}
int main(void) {
    struct zaf_state s={0};struct fake f={0};
    assert(!smoke(&s,&f) && s.sessions==1 && s.moves==2 && s.parked && !s.faulted);
    assert(!smoke(&s,&f) && s.sessions==2 && s.moves==4 && s.parked && !s.faulted);
    assert(f.n==20 && s.position==ZAF_NO_FOCUS); /* powered-down pose not invented */
    const unsigned regs[]={2,6,7,3,3,3,3,3,3,3};
    const unsigned values[]={2,64,5,430,370,386,370,420,470,512};
    const uint64_t times[]={0,1000,1100,1200,21200,31200,41200,51200,61200,71200};
    for(unsigned run=0;run<2;run++) for(unsigned i=0;i<10;i++) {
        unsigned j=run*10+i;
        assert(f.row[j].reg==regs[i] && f.row[j].value==values[i]);
        assert(f.row[j].us-f.row[run*10].us==times[i]);
    }
    unsigned n=f.n;assert(!zaf_close(&s) && s.sessions==2 && s.moves==4 && f.n==n);
    assert(start(&s,&f)==ENOSPC && f.n==n); /* no third init/park budget loophole */
    /* NACK at first init/park, second init/focus/park: no subsequent motor I/O. */
    const unsigned fail[]={4,8,14,16,18};
    for(unsigned i=0;i<5;i++) {
        s=(struct zaf_state){0};f=(struct fake){.fail=fail[i]};
        int e=smoke(&s,&f);if(!e)e=smoke(&s,&f);
        assert(e==EIO && s.faulted && !s.parked && s.position==ZAF_NO_FOCUS && f.n==fail[i]);
        n=f.n;assert(start(&s,&f)==EIO && zaf_close(&s)==EIO && zaf_set_focus(&s,370)==EIO && f.n==n);
    }
    /* HOST seed to test the 96 boundary without a long synthetic movement loop. */
    s=(struct zaf_state){0};f=(struct fake){0};assert(!start(&s,&f));s.moves=95;
    assert(!zaf_set_focus(&s,386) && s.moves==96 && !zaf_close(&s));
    assert(!start(&s,&f) && s.moves==96);n=f.n;
    assert(zaf_set_focus(&s,386)==ENOSPC && f.n==n && !zaf_close(&s) && s.moves==96);
    /* Unknown active pose, and unclean inactive state, cannot mint a receipt. */
    s=(struct zaf_state){0};f=(struct fake){0};assert(!start(&s,&f));s.position=ZAF_NO_FOCUS;n=f.n;
    assert(zaf_close(&s)==EIO && start(&s,&f)==EIO && f.n==n && s.faulted);
    s=(struct zaf_state){.started=true,.position=ZAF_NO_FOCUS};f=(struct fake){0};
    assert(start(&s,&f)==EIO && zaf_close(&s)==EIO && !f.n);
    puts("HOST PASS: two clean sessions20 fake writes, exact stock commands/delays, boot moves2->4, max2 sessions, sticky NACK/unknown, 96 never reset. Native v4 UNTESTED.");
}
