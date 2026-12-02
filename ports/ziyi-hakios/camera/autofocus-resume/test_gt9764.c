/* SYNTHETIC host only. These bounds are NOT device calibration. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ziyi_gt9764.h"
#include "ziyi_af_profile.h"

static unsigned tests;
struct mock {
    unsigned calls, nwait, fail_on;
    uint8_t bytes[64][3]; unsigned len[64]; uint32_t waits[64];
};
static bool put(void *ctx, uint8_t slave, const uint8_t *b, unsigned n)
{
    struct mock *m=ctx;
    assert(slave==0x0c && (n==2 || n==3) && m->calls<64);
    memcpy(m->bytes[m->calls],b,n); m->len[m->calls++]=n;
    return !m->fail_on || m->calls!=m->fail_on;
}
static void wait_mock(void *ctx, uint32_t t)
{
    struct mock *m=ctx;
    assert(m->nwait<64); m->waits[m->nwait++]=t;
}
static const struct zaf_profile fixture={15,300,800,350,780,50,10,10000};
static const struct zaf_profile empty={ZIYI_AF_PROFILE_PROOFS,
    ZIYI_AF_MIN_CODE,ZIYI_AF_MAX_CODE,ZIYI_AF_INFINITY_CODE,ZIYI_AF_MACRO_CODE,
    ZIYI_AF_COARSE_STEP,ZIYI_AF_FINE_STEP,ZIYI_AF_DWELL_US};
static void boot(struct zaf_state *s,struct mock *m)
{
    *s=(struct zaf_state){0}; *m=(struct mock){0};
    struct zaf_io io={m,put,wait_mock};
    assert(zaf_open(s,true,true,&fixture,&io)==0); tests++;
}
static void disabled(void)
{
    struct zaf_state s={0}; struct mock m={0}; struct zaf_io io={&m,put,wait_mock};
    assert(ZIYI_AF_PROFILE_READY==0);
    assert(zaf_open(&s,true,true,&empty,&io)==ENOTSUP);
    assert(zaf_open(&s,false,true,&fixture,&io)==ENOTSUP);
    assert(zaf_open(&s,true,false,&fixture,&io)==ENOTSUP);
    assert(zaf_set_focus(&s,370)==ENOTSUP && zaf_close(&s)==0);
    assert(!m.calls && !m.nwait && !s.active && s.position==ZAF_NO_FOCUS); tests++;
    for (unsigned bit=0;bit<4;bit++) {
        struct zaf_profile p=fixture; p.proofs&=~(1u<<bit);
        assert(zaf_open(&s,true,true,&p,&io)==ENOTSUP && !m.calls); tests++;
    }
    struct zaf_profile p=fixture; p.min_code=0; assert(!zaf_profile_ok(&p));
    p=fixture;p.max_code=1023;assert(!zaf_profile_ok(&p));
    p=fixture;p.min_code=371;assert(!zaf_profile_ok(&p));
    p=fixture;p.max_code=511;assert(!zaf_profile_ok(&p));
    p=fixture;p.macro_code=p.infinity_code;assert(!zaf_profile_ok(&p));
    p=fixture;p.coarse_step=51;assert(!zaf_profile_ok(&p));
    p=fixture;p.coarse_step=0;assert(!zaf_profile_ok(&p));
    p=fixture;p.fine_step=0;assert(!zaf_profile_ok(&p));
    p=fixture;p.dwell_us=9999;assert(!zaf_profile_ok(&p)); tests+=9;
}
static void encoding_and_failure(void)
{
    struct zaf_state s;struct mock m;boot(&s,&m);
    const uint8_t expect[5][3]={{2,2,0},{6,0x40,0},{7,5,0},{3,1,0xae},{3,1,0x72}};
    const uint32_t waits[5]={1000,100,100,20000,10000};
    assert(m.calls==5 && m.nwait==5 && !memcmp(m.bytes,expect,sizeof(expect)));
    assert(!memcmp(m.waits,waits,sizeof(waits)) && s.active && s.position==370); tests++;
    struct zaf_io io={&m,put,wait_mock};
    assert(zaf_open(&s,true,true,&fixture,&io)==EBUSY && m.calls==5);
    assert(zaf_set_focus(&s,420)==0 && s.position==420 && m.bytes[5][1]==1 && m.bytes[5][2]==0xa4);
    assert(zaf_set_focus(&s,471)==ERANGE && s.position==420 && m.calls==6);
    assert(zaf_set_focus(&s,420)==0 && m.calls==6);
    assert(zaf_set_focus(&s,UINT32_MAX)==ERANGE && m.calls==6); tests+=5;
    assert(zaf_close(&s)==0 && m.calls==8 && !s.active && s.position==ZAF_NO_FOCUS);
    assert(m.bytes[6][1]==1 && m.bytes[6][2]==0xd6); /* 470 */
    assert(m.bytes[7][1]==2 && m.bytes[7][2]==0); /* 512, not zero */
    unsigned count=m.calls;assert(zaf_close(&s)==0 && m.calls==count); tests+=2;
    for(unsigned fail=1;fail<=5;fail++) {
        s=(struct zaf_state){0};m=(struct mock){.fail_on=fail};
        assert(zaf_open(&s,true,true,&fixture,&io)==EIO);
        assert(s.faulted && !s.active && s.position==ZAF_NO_FOCUS && m.calls==fail);
        assert(zaf_set_focus(&s,400)==EIO && zaf_close(&s)==EIO);
        assert(zaf_open(&s,true,true,&fixture,&io)==EIO && m.calls==fail); tests++;
    }
    boot(&s,&m);m.fail_on=6;
    assert(zaf_set_focus(&s,400)==EIO && s.position==ZAF_NO_FOCUS);
    assert(zaf_close(&s)==EIO && m.calls==6); tests++;
    boot(&s,&m);m.fail_on=7;
    assert(zaf_close(&s)==EIO && s.faulted && m.calls==7);
    assert(zaf_close(&s)==EIO && m.calls==7); tests++;
}
static void bounded(void)
{
    /* Exhaustive requests are issued to this mock only, never a bus. */
    for (uint32_t at=300;at<=800;at+=25) for(uint32_t to=0;to<1100;to++) {
        struct mock m={0};struct zaf_state s={.profile=fixture,.io={&m,put,wait_mock},.position=at,.active=true};
        uint32_t delta=to>at?to-at:at-to;
        int e=zaf_set_focus(&s,to);
        if(to<300 || to>800 || delta>50) assert(e==ERANGE && !m.calls && s.position==at);
        else { assert(e==0 && m.calls==(delta!=0) && s.position==to);
            if(delta) assert(m.bytes[0][0]==3 && (((uint32_t)m.bytes[0][1]<<8)|m.bytes[0][2])==to); }
        tests++;
    }
    for(uint32_t at=300;at<=800;at++) {
        struct mock m={0};struct zaf_state s={.profile=fixture,.io={&m,put,wait_mock},.position=at,.active=true};
        assert(zaf_close(&s)==0 && m.calls<=6);
        uint32_t previous=at;
        for(unsigned i=0;i<m.calls;i++) {
            uint32_t v=((uint32_t)m.bytes[i][1]<<8)|m.bytes[i][2];
            uint32_t delta=v>previous?v-previous:previous-v;
            assert(v>=300 && v<=800 && delta<=50 && m.waits[i]==10000);
            previous=v;
        }
        assert(previous==512);tests++;
    }
}
int main(void)
{
    disabled();encoding_and_failure();bounded();
    printf("PASS %u host mock checks; production profile disabled; zero hardware access\n",tests);
}
