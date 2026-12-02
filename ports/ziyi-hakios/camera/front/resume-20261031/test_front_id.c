/* SPDX-License-Identifier: MIT
 * HOST MOCK ONLY. No executable in this file can communicate with a phone. */
#include "front_id.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

struct mock {
    struct zfi_session *session;
    uint64_t now;
    uint32_t proofs, values[9], delay_total, mutations;
    int acquire_rc, qualify_rc, prepare_rc, read_rc, finish_rc;
    int fail_power, power_rc, delay_mode;
    unsigned acquired, released, prepared, powered, reads, finishes;
    unsigned delays, finish_writes, reenter;
    bool wrong_profile, restore_lie, read_late;
    size_t read_count;
    uint8_t bytes[2];
    struct zfi_step trace[20];
};
static unsigned cases;
static uint64_t now_us(void *v) { return ((struct mock *)v)->now; }
static int acquire(void *v, const struct zfi_profile *p, uint32_t us)
{
    struct mock *m=v; assert(p && us && us<=ZFI_CALL_LIMIT_US); m->now+=50;
    if (!m->acquire_rc) ++m->acquired;
    return m->acquire_rc;
}
static void release(void *v, bool poisoned)
{
    struct mock *m=v; assert(m->acquired==1 && m->released==0);
    assert(poisoned==(m->session->state==ZFI_POISONED)); ++m->released;
}
static int qualify(void *v, const struct zfi_profile *p, struct zfi_qualification *q, uint32_t us)
{
    struct mock *m=v; assert(us && m->acquired && !m->mutations); m->now+=50;
    *q=(struct zfi_qualification){.profile=m->wrong_profile ? NULL : p,.verified=m->proofs};
    return m->qualify_rc;
}
static int prepare(void *v, const struct zfi_profile *p, uint32_t us)
{
    struct mock *m=v; assert(us && m->proofs==ZFI_REQUIRED_PROOFS); m->now+=50;
    ++m->prepared; ++m->mutations;
    if (m->reenter) assert(zfi_run(m->session,p->role)==ZFI_USED);
    return m->prepare_rc;
}
static int power(void *v, const struct zfi_profile *p, const struct zfi_step *s, uint32_t us)
{
    struct mock *m=v; bool listed=false;
    assert(m->prepared && us && us<=ZFI_CALL_LIMIT_US);
    for (unsigned i=0;i<p->up_count;++i) if (s==&p->up[i]) listed=true;
    for (unsigned i=0;i<p->down_count;++i) if (s==&p->down[i]) listed=true;
    assert(listed && s->kind<9 && s->kind!=4 && s->kind!=5 && s->kind!=7);
    if (s->kind!=ZFI_MCLK && s->kind!=ZFI_RESET) {
        const struct zfi_rail *r=zfi_rail(p,s->kind); assert(r);
        assert(r->pm_base>=0x4000 && r->pm_base<=0x4400);
        if (s->kind==ZFI_CUSTOM1) assert(r->pm_base==0x4100 && r->microvolts==1200000);
        assert(s->value<=1);
    } else if (s->kind==ZFI_MCLK) assert(s->value==0 || s->value==19200000);
    else assert(s->value<=1);
    assert(m->powered<20);
    m->trace[m->powered++]=*s;
    m->values[s->kind]=s->value; /* failure can occur AFTER mutation */
    ++m->mutations; m->now+=100;
    return (int)m->powered==m->fail_power ? m->power_rc : ZFI_OK;
}
static int pause_us(void *v, uint32_t us)
{
    struct mock *m=v; assert(us && us<=11000); ++m->delays; m->delay_total+=us;
    if (m->delay_mode==1) return 0; /* frozen or no-op delay */
    if (m->delay_mode==2) { m->now-=1; return 0; }
    m->now+=us+(m->delay_mode==3 ? 20001u : 0u);
    return ZFI_OK;
}
static int read_id(void *v, const struct zfi_profile *p, const struct zfi_read_contract *r,
                   uint8_t rx[2], size_t *got, uint32_t us)
{
    struct mock *m=v;
    assert(r==&p->id && r->tx_count==2 && r->rx_count==2 && us && us<=ZFI_ID_LIMIT_US);
    assert(m->values[ZFI_MCLK]==19200000 && m->values[ZFI_RESET]==1);
    if (p->role==ZFI_FRONT_MAIN) {
        assert(p->cci_controller==0 && p->cci_master==0 && r->address_7bit==0x10);
        assert(r->tx[0]==0 && r->tx[1]==0 && p->dt_slot==1);
    } else {
        assert(p->cci_controller==1 && p->cci_master==1 && r->address_7bit==0x20);
        assert(r->tx[0]==0x0f && r->tx[1]==0x16 && p->dt_slot==4);
    }
    ++m->reads; assert(m->reads==1);
    *got=m->read_count; rx[0]=m->bytes[0]; rx[1]=m->bytes[1];
    m->now+=m->read_late ? us+1 : 100;
    return m->read_rc;
}
static int finish(void *v, const struct zfi_profile *p, bool writes,
                  uint32_t kinds, bool *restored, uint32_t us)
{
    struct mock *m=v; assert(p && m->prepared && us && us<=ZFI_FINISH_LIMIT_US);
    assert(!(kinds&((1u<<4)|(1u<<5)|(1u<<7)))); ++m->finishes;
    if (writes) { ++m->finish_writes; memset(m->values,0,sizeof(m->values)); }
    *restored=writes && !m->restore_lie && !m->finish_rc;
    m->now+=100;
    return m->finish_rc;
}
static void setup(struct zfi_session *s, struct mock *m, enum zfi_role role)
{
    const struct zfi_profile *p=zfi_profile(role);
    *m=(struct mock){.session=s,.now=100000,.proofs=ZFI_REQUIRED_PROOFS,.read_count=2,
                    .power_rc=ZFI_IO,.bytes={(uint8_t)(p->id.expected>>8),(uint8_t)p->id.expected}};
    struct zfi_ops o={.ctx=m,.now_us=now_us,.acquire=acquire,.release=release,.qualify=qualify,
        .prepare=prepare,.power=power,.delay_us=pause_us,.read_id=read_id,.finish=finish};
    assert(zfi_init(s,&o)==0); ++cases;
}
static void released(struct mock *m)
{ assert(m->acquired==1 && m->released==1); }
static void no_writes(struct mock *m)
{ assert(m->mutations==0 && m->reads==0 && m->finishes==0); }
static void stock_profiles(void)
{
    static const struct zfi_step main_up[]={{2,1,0},{1,1,0},{3,1,0},{8,1,1000},{0,19200000,5000}};
    static const struct zfi_step main_dn[]={{0,0,1000},{8,0,1000},{3,0,0},{1,0,0},{2,0,0}};
    static const struct zfi_step aux_up[]={{8,0,1000},{3,1,0},{1,1,0},{6,1,0},{0,19200000,1000},{8,1,11000}};
    static const struct zfi_step aux_dn[]={{8,0,1000},{0,0,1000},{6,0,0},{1,0,0},{3,0,0}};
    const struct zfi_profile *p=zfi_profile(ZFI_FRONT_MAIN), *a=zfi_profile(ZFI_FRONT_AUX);
    assert(p && a && !zfi_profile((enum zfi_role)1)); /* cdev sensor1 is BACK */
    assert(p->up_count==5 && p->down_count==5 && a->up_count==6 && a->down_count==5);
    assert(!memcmp(p->up,main_up,sizeof(main_up)) && !memcmp(p->down,main_dn,sizeof(main_dn)));
    assert(!memcmp(a->up,aux_up,sizeof(aux_up)) && !memcmp(a->down,aux_dn,sizeof(aux_dn)));
    assert(p->cci_pa==0x0ac4f000 && a->cci_pa==0x0ac50000);
    assert(p->pin_pair[0]==70 && p->pin_pair[1]==71 && a->pin_pair[0]==76 && a->pin_pair[1]==77);
    assert(p->mclk_gpio==64 && p->reset_gpio==20 && a->mclk_gpio==68 && a->reset_gpio==80);
    assert(p->mclk_cmd==0x17000 && p->mclk_branch==0x17018 && a->mclk_cmd==0x17070 && a->mclk_branch==0x17088);
    assert(p->csiphy_index==4 && a->csiphy_index==3 && p->lane_assign==0x3210 && a->lane_assign==0x10);
    assert(p->lanes==4 && a->lanes==2 && p->orientation[2]==270 && a->orientation[2]==270);
    assert(zfi_rail(p,ZFI_VDIG)->pm_base==0x4000 && zfi_rail(p,ZFI_VANA)->pm_base==0x4300);
    assert(!zfi_rail(p,ZFI_CUSTOM1) && !zfi_rail(a,ZFI_VDIG));
    assert(zfi_rail(a,ZFI_VANA)->pm_base==0x4200 && zfi_rail(a,ZFI_CUSTOM1)->microvolts==1200000);
    assert(zfi_rail(a,ZFI_CUSTOM1)->minimum_parent_microvolts==1304000);
    assert(!strcmp(zfi_rail(a,ZFI_CUSTOM1)->parent_regulator,"pm7325_s8"));
    assert(zfi_rail(p,ZFI_VDIG)->minimum_parent_microvolts==1128000);
    assert(zfi_rail(p,ZFI_VANA)->minimum_parent_microvolts==2928000);
    assert(zfi_rail(a,ZFI_VANA)->minimum_parent_microvolts==2992000);
    assert(!zfi_rail(NULL,0));
    uint32_t plan[5];
    assert(zfi_cci_id_plan(ZFI_FRONT_MAIN,plan)==0);
    assert(plan[0]==0x101 && plan[1]==6 && plan[2]==0x2b && plan[3]==0x2a && plan[4]==7);
    assert(zfi_cci_id_plan(ZFI_FRONT_AUX,plan)==0 && plan[0]==0x201 && plan[2]==0x160f2b);
    assert(zfi_cci_id_plan((enum zfi_role)1,plan)==ZFI_ARGUMENT);
    assert(zfi_cci_id_plan(ZFI_FRONT_MAIN,NULL)==ZFI_ARGUMENT);
    ++cases;
}
static void per_role(enum zfi_role role)
{
    struct zfi_session s; struct mock m;
    const struct zfi_profile *p=zfi_profile(role);
    setup(&s,&m,role); m.reenter=1;
    assert(zfi_run(&s,role)==0 && s.result.id_match && s.result.cleanup_complete);
    assert(s.result.up_completed==p->up_count && s.result.down_completed==p->down_count);
    assert(m.powered==p->up_count+p->down_count && m.reads==1 && m.finish_writes==1);
    assert(m.delay_total==(role==ZFI_FRONT_MAIN ? 8000u : 15000u));
    assert(!memcmp(m.trace,p->up,p->up_count*sizeof(struct zfi_step)));
    assert(!memcmp(m.trace+p->up_count,p->down,p->down_count*sizeof(struct zfi_step)));
    released(&m); assert(zfi_run(&s,role)==ZFI_USED && m.reads==1);
    for (unsigned i=0;i<9;++i) {
        setup(&s,&m,role); m.proofs&=~(1u<<i);
        assert(zfi_run(&s,role)==ZFI_UNQUALIFIED); no_writes(&m); released(&m);
    }
    setup(&s,&m,role); m.wrong_profile=true;
    assert(zfi_run(&s,role)==ZFI_UNQUALIFIED); no_writes(&m); released(&m);
    setup(&s,&m,role); m.acquire_rc=ZFI_BUSY;
    assert(zfi_run(&s,role)==ZFI_BUSY && !m.acquired && !m.released); no_writes(&m);
    setup(&s,&m,role); m.qualify_rc=ZFI_IO;
    assert(zfi_run(&s,role)==ZFI_IO); no_writes(&m); released(&m);
    setup(&s,&m,role); m.prepare_rc=ZFI_IO;
    assert(zfi_run(&s,role)==ZFI_IO && m.powered==0 && m.finishes==1 && m.reads==0); released(&m);
    setup(&s,&m,role); m.prepare_rc=ZFI_UNCERTAIN;
    assert(zfi_run(&s,role)==ZFI_UNCERTAIN && !m.finish_writes && s.state==ZFI_POISONED); released(&m);
    for (unsigned i=1;i<=p->up_count;++i) {
        setup(&s,&m,role); m.fail_power=(int)i;
        assert(zfi_run(&s,role)==ZFI_IO && !m.reads && m.finish_writes==1);
        assert(s.result.failed_phase==ZFI_POWER_UP && s.result.failed_step==i-1);
        unsigned at=i;
        for (unsigned k=0;k<p->down_count;++k) {
            if (!(s.result.attempted_kinds&(1u<<p->down[k].kind))) continue;
            assert(at<m.powered && !memcmp(&m.trace[at++],&p->down[k],sizeof(struct zfi_step)));
        }
        assert(at==m.powered && s.result.cleanup_complete); released(&m);
        setup(&s,&m,role); m.fail_power=(int)i; m.power_rc=ZFI_UNCERTAIN;
        assert(zfi_run(&s,role)==ZFI_UNCERTAIN && m.powered==i && !m.reads);
        assert(!m.finish_writes && !s.result.cleanup_complete && s.state==ZFI_POISONED); released(&m);
    }
    for (unsigned i=1;i<=p->down_count;++i) {
        setup(&s,&m,role); m.fail_power=(int)(p->up_count+i);
        assert(zfi_run(&s,role)==ZFI_IO && s.result.id_match && s.result.cleanup_error==ZFI_IO);
        assert(s.result.cleanup_failed_phase==ZFI_POWER_DOWN && s.result.cleanup_failed_step==i-1);
        assert(m.finishes==1); released(&m);
        setup(&s,&m,role); m.fail_power=(int)(p->up_count+i); m.power_rc=ZFI_UNCERTAIN;
        assert(zfi_run(&s,role)==ZFI_UNCERTAIN && s.result.id_match && !m.finish_writes);
        assert(m.powered==p->up_count+i && s.state==ZFI_POISONED); released(&m);
    }
    for (size_t n=0;n<4;++n) if (n!=2) {
        setup(&s,&m,role); m.read_count=n;
        assert(zfi_run(&s,role)==ZFI_SHORT && !s.result.id_match && s.result.id_reads==1); released(&m);
    }
    static const uint16_t wrong[]={0,0xffff,0x0766,0x0846,0x4208};
    for (unsigned i=0;i<sizeof(wrong)/sizeof(*wrong);++i) {
        setup(&s,&m,role); m.bytes[0]=(uint8_t)(wrong[i]>>8); m.bytes[1]=(uint8_t)wrong[i];
        assert(zfi_run(&s,role)==ZFI_ID_MISMATCH && !s.result.id_match); released(&m);
    }
    setup(&s,&m,role); m.read_rc=ZFI_IO;
    assert(zfi_run(&s,role)==ZFI_IO && m.reads==1 && !s.result.id_match); released(&m);
    setup(&s,&m,role); m.read_rc=ZFI_UNCERTAIN;
    assert(zfi_run(&s,role)==ZFI_UNCERTAIN && m.powered==p->up_count && !m.finish_writes); released(&m);
    setup(&s,&m,role); m.read_late=true;
    assert(zfi_run(&s,role)==ZFI_TIMEOUT && !s.result.id_match && m.finish_writes==1); released(&m);
    for (int i=1;i<=3;++i) {
        setup(&s,&m,role); m.delay_mode=i;
        assert(zfi_run(&s,role)==(i==3 ? ZFI_TIMEOUT : ZFI_CLOCK));
        assert(!m.reads); if (i!=3) assert(!m.finish_writes && s.state==ZFI_POISONED); released(&m);
    }
    setup(&s,&m,role); m.restore_lie=true;
    assert(zfi_run(&s,role)==ZFI_RESTORE && s.result.id_match && !s.result.cleanup_complete); released(&m);
    setup(&s,&m,role); m.finish_rc=ZFI_IO;
    assert(zfi_run(&s,role)==ZFI_IO && s.result.id_match && !s.result.cleanup_complete);
    assert(s.result.cleanup_failed_phase==ZFI_FINISH); released(&m);
    setup(&s,&m,role); m.finish_rc=ZFI_UNCERTAIN;
    assert(zfi_run(&s,role)==ZFI_UNCERTAIN && s.state==ZFI_POISONED); released(&m);
    setup(&s,&m,role);
    assert(zfi_run(&s,(enum zfi_role)1)==ZFI_ARGUMENT); no_writes(&m);
    assert(zfi_run(NULL,role)==ZFI_ARGUMENT && zfi_init(NULL,&s.ops)==ZFI_ARGUMENT);
    struct zfi_ops bad=s.ops; bad.power=NULL;
    assert(zfi_init(&s,&bad)==ZFI_ARGUMENT);
}
int main(void)
{
    stock_profiles(); per_role(ZFI_FRONT_MAIN); per_role(ZFI_FRONT_AUX);
    printf("PASS HOST MOCK ONLY: %u scenarios; two roles; no native front proof\n",cases);
    return 0;
}
