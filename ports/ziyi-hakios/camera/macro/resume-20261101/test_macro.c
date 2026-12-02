/* HOST MACRO MODEL ONLY: neither fake register contents nor returned ID is evidence. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "macro_path.inc"
struct reg {uint64_t a;uint32_t v;};
struct model {
    struct reg r[100];unsigned nr,writes,fail_at,fail_readback_at,after_fault,reads,pmwrites;
    uint8_t pm[0x5000],chip;uint64_t now;bool faulted,pending_readback;
    uint16_t id;int read_rc;size_t read_count;
};
static unsigned cases;
static uint32_t *reg(struct model *m,uint64_t a)
{for(unsigned i=0;i<m->nr;++i)if(m->r[i].a==a)return &m->r[i].v;
 assert(m->nr<100);m->r[m->nr]=(struct reg){a,0};return &m->r[m->nr++].v;}
static bool gate(uint64_t a)
{return a==ZMH_GCC_AHB||a==ZMH_GCC_XO||(a>=ZMH_CAM(0x17018)&&a<=ZMH_CAM(0x170a4)&&(a-ZMH_CAM(0x17018))%0x1c==0);}
static void permitted(uint64_t a,bool write)
{
    /* Controller apertures, PLLs, slowAHB and CCI RCGs are hard-forbidden. */
    assert(!(a>=0x0ac00000&&a<0x0ad00000));
    assert(!(a>=ZMH_CAM(0)&&a<ZMH_CAM(0x10000)));
    if(a==ZMH_GCC_AHB||a==ZMH_GCC_XO)return;
    if(a>=ZMH_GPIO(0)&&a<ZMH_GPIO(160)) {
        if(write)assert(a==ZMH_GPIO(78)||a==ZMH_GPIO(78)+4||a==ZMH_GPIO(66)||a==ZMH_GPIO(61)||a==ZMH_GPIO(61)+4);
        return;
    }
    if(a==ZMH_CAM(0x15150)||a==ZMH_CAM(0x15120)||
       (a>=ZMH_CAM(0x17038)&&a<=ZMH_CAM(0x17050)))return;
    if(!write&&(a==ZMH_CAM(0x150b0)||a==ZMH_CAM(0x150cc)||gate(a)))return;
    assert(!"forbidden hardware access");
}
static bool mutation(struct model *m)
{if(m->faulted)++m->after_fault;if(++m->writes==m->fail_at){m->faulted=true;return false;}return true;}
static bool readable(struct model *m)
{
    if(m->pending_readback) {
        m->pending_readback=false;
        if(m->writes==m->fail_readback_at){m->faulted=true;return false;}
    }
    return true;
}
static bool rd(void *v,uint64_t a,uint32_t *x)
{struct model *m=v;permitted(a,false);++m->now;if(!readable(m))return false;*x=*reg(m,a);return true;}
static bool wr(void *v,uint64_t a,uint32_t x)
{
    struct model *m=v;permitted(a,true);++m->now;if(!mutation(m))return false;m->pending_readback=true;
    if(gate(a)||a==ZMH_CAM(0x15120)) {
        bool on=(x&1)!=0;if(a==ZMH_CAM(0x15120))on=!on;
        if(a==ZMH_CAM(0x15120))x=on?(x|(1u<<31)):(x&~(1u<<31));
        else x=on?(x&~(1u<<31)):(x|(1u<<31));
    }
    if(a==ZMH_CAM(0x17038))x&=~1u;
    *reg(m,a)=x;return true;
}
static uint64_t now(void *v){return ((struct model *)v)->now;}
static void delay(void *v,uint32_t n){((struct model *)v)->now+=n;}
static bool pmrd(void *v,uint8_t sid,uint16_t r,uint8_t *p,unsigned n,uint32_t timeout)
{
    struct model *m=v;if(timeout<1000)return false;m->now+=1000;if(!readable(m))return false;
    if(sid==8){if(r==0x100){assert(n==4);memset(p,0,4);p[3]=1;return true;}
        assert(r==0x950&&n==1);*p=m->chip;return true;}
    assert(sid==9&&r+n<sizeof(m->pm));
    if((r&255)==8){assert(n==1);*p=(m->pm[(r&0xff00)+0x46]&0x80)?0x80:0;}
    else memcpy(p,m->pm+r,n);return true;
}
static bool pmwr(void *v,uint8_t sid,uint16_t r,const uint8_t *p,unsigned n,uint32_t timeout)
{
    struct model *m=v;assert(timeout);m->now+=1000;++m->pmwrites;if(!mutation(m))return false;m->pending_readback=true;
    if(sid==8){assert(r==0x950&&n==1);m->chip=*p;return true;}
    assert(sid==9&&(r&0xff00)==0x4500);
    assert(((r&255)==0x40&&n==2)||(((r&255)==0x45||(r&255)==0x46)&&n==1));
    memcpy(m->pm+r,p,n);return true;
}
static int id_read(struct zmh *h,uint8_t rx[2],size_t *n)
{
    struct model *m=h->io.ctx;assert(++m->reads==1);
    assert(*reg(m,ZMH_GPIO(78)+4)&2);assert(*reg(m,ZMH_CAM(0x17050))&1);
    assert(*reg(m,ZMH_CAM(0x1703c))==1);
    assert(*reg(m,ZMH_GPIO(61)+4)&2);assert(m->pm[0x4546]&0x80);
    assert((m->pm[0x4540]|m->pm[0x4541]<<8)==1800);
    assert(h->p->id.address_7bit==0x37&&h->p->id.tx[0]==0xf0&&h->p->id.tx_count==1);
    m->now+=1000;rx[0]=(uint8_t)(m->id>>8);rx[1]=(uint8_t)m->id;*n=m->read_count;return m->read_rc;
}
static void setup(struct model *m,struct zmh *h)
{
    *m=(struct model){.now=100000,.id=0x02e0,.read_count=2};
    *reg(m,ZMH_CAM(0x15120))=1;
    for(unsigned i=0;i<6;++i)*reg(m,ZMH_CAM(0x17018+0x1c*i))=1u<<31;
    *reg(m,ZMH_GCC_AHB)=*reg(m,ZMH_GCC_XO)=1u<<31;
    struct zmh_io io={m,rd,wr,now,delay,pmrd,pmwr,NULL};assert(zmb_init(h,&io)==0);++cases;
}
static void restored(struct model *m,struct zmh *h)
{
    assert(!zmb_close(h)&&h->clocks_restored&&!h->poison&&!m->after_fault);
    assert(m->chip==0);for(unsigned i=0;i<sizeof(m->pm);++i)assert(!m->pm[i]);
    for(unsigned i=0;i<h->nrw;++i)assert((*reg(m,h->rw[i].pa)&h->rw[i].mask)==h->rw[i].before);
}
static int start(struct zmh *h,struct zmi_result *r)
{int rc=zmh_pm_qualify(h);if(!rc)rc=zmb_open(h);if(!rc)rc=zmb_run(h,ZMB_PIN_ORDER_TRIAL,id_read,r);return rc;}
int main(void)
{
    struct model m;struct zmh h;struct zmi_result r;
    setup(&m,&h);assert(!start(&h,&r)&&r.id_match&&r.cleanup_complete);restored(&m,&h);unsigned points=m.writes;
    setup(&m,&h);assert(!zmh_pm_qualify(&h)&&!zmb_open(&h));unsigned before=m.writes;
    assert(zmb_run(&h,0,id_read,&r)==ZMI_UNQUALIFIED&&m.writes==before&&!m.reads);restored(&m,&h);
    setup(&m,&h);assert(!start(&h,&r));before=m.writes;
    assert(zmb_run(&h,7475,id_read,&r)==ZMI_UNQUALIFIED&&m.writes==before&&m.reads==1);restored(&m,&h);
    const uint16_t bad[]={0,0xffff,0xe002,0x0766,0x0355};
    for(unsigned i=0;i<5;++i){setup(&m,&h);m.id=bad[i];assert(start(&h,&r)==ZMI_ID_MISMATCH&&!r.id_match);restored(&m,&h);}
    setup(&m,&h);m.read_rc=ZMI_IO;assert(start(&h,&r)==ZMI_IO&&!r.id_match);restored(&m,&h);
    setup(&m,&h);m.read_count=1;assert(start(&h,&r)==ZMI_SHORT);restored(&m,&h);
    setup(&m,&h);m.read_rc=ZMI_UNCERTAIN;assert(start(&h,&r)==ZMI_UNCERTAIN);before=m.writes;
    assert(zmb_close(&h)==ZMI_UNCERTAIN&&h.poison&&m.writes==before);
    setup(&m,&h);*reg(&m,ZMH_GPIO(74))=512;assert(zmb_preflight(&h)==ZMI_BUSY&&!m.writes);
    setup(&m,&h);*reg(&m,ZMH_GPIO(75))=512;assert(zmb_preflight(&h)==ZMI_BUSY&&!m.writes);
    setup(&m,&h);*reg(&m,ZMH_GPIO(61)+4)=1;assert(zmb_preflight(&h)==ZMI_BUSY&&!m.writes);
    setup(&m,&h);*reg(&m,ZMH_GPIO(78)+4)=1;assert(zmb_preflight(&h)==ZMI_BUSY&&!m.writes);
    setup(&m,&h);*reg(&m,ZMH_GPIO(74))=UINT32_MAX;assert(zmb_preflight(&h)==ZMI_IO&&!m.writes);
    setup(&m,&h);*reg(&m,ZMH_GPIO(21)+4)=1;assert(zmb_preflight(&h)==ZMI_BUSY&&!m.writes);
    setup(&m,&h);m.pm[0x4146]=0x80;assert(zmh_pm_qualify(&h)==ZMI_BUSY&&!m.writes);
    setup(&m,&h);m.pm[0x4446]=0x80;assert(zmh_pm_qualify(&h)==ZMI_BUSY&&!m.writes);
    setup(&m,&h);m.pm[0x4546]=0x80;assert(zmh_pm_qualify(&h)==ZMI_BUSY&&!m.writes);
    setup(&m,&h);*reg(&m,ZMH_CAM(0x150b0))=1;assert(zmb_open(&h)==ZMI_BUSY&&!m.reads&&!m.pmwrites);restored(&m,&h);
    setup(&m,&h); /* Restore saved nonzero voltage/mode/enable control bits, not zeros. */
    m.chip=0x40;
    const unsigned rail[]={0x4500};
    const unsigned mv[]={1800};
    for(unsigned i=0;i<1;++i){m.pm[rail[i]+0x40]=(uint8_t)mv[i];m.pm[rail[i]+0x41]=(uint8_t)(mv[i]>>8);
        m.pm[rail[i]+0x45]=0x15;m.pm[rail[i]+0x46]=0x20;}
    uint8_t saved[sizeof(m.pm)];memcpy(saved,m.pm,sizeof(saved));
    assert(!start(&h,&r)&&r.id_match&&r.cleanup_complete&&!zmb_close(&h));
    assert(!memcmp(saved,m.pm,sizeof(saved))&&m.chip==0x40);
    for(unsigned i=1;i<=points;++i) {
        setup(&m,&h);m.fail_at=i;(void)start(&h,&r);(void)zmb_close(&h);
        assert(m.faulted&&h.poison&&!m.after_fault);
    }
    for(unsigned i=1;i<=points;++i) {
        setup(&m,&h);m.fail_readback_at=i;(void)start(&h,&r);(void)zmb_close(&h);
        assert(m.faulted&&h.poison&&!m.after_fault);
    }
    printf("PASS HOST MACRO MODEL ONLY: %u cases, %u write faults + %u readback faults; CCI/PLL access hard-forbidden\n",cases,points,points);
    return 0;
}
