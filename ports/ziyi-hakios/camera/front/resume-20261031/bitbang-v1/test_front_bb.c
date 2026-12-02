/* HOST MODEL ONLY: neither fake register contents nor returned ID is evidence. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "front_bb_path.inc"
struct reg {uint64_t a;uint32_t v;};
struct model {
    struct reg r[100];unsigned nr,writes,fail_at,after_fault,reads,pmwrites;
    uint8_t pm[0x5000],chip;uint64_t now;bool faulted;
    uint16_t id;int read_rc;size_t read_count;
};
static unsigned cases;
static uint32_t *reg(struct model *m,uint64_t a)
{for(unsigned i=0;i<m->nr;++i)if(m->r[i].a==a)return &m->r[i].v;
 assert(m->nr<100);m->r[m->nr]=(struct reg){a,0};return &m->r[m->nr++].v;}
static bool gate(uint64_t a)
{return a==ZFH_GCC_AHB||a==ZFH_GCC_XO||(a>=ZFH_CAM(0x17018)&&a<=ZFH_CAM(0x170a4)&&(a-ZFH_CAM(0x17018))%0x1c==0);}
static void permitted(uint64_t a,bool write)
{
    /* Controller apertures, PLLs, slowAHB and CCI RCGs are hard-forbidden. */
    assert(!(a>=0x0ac00000&&a<0x0ad00000));
    assert(!(a>=ZFH_CAM(0)&&a<ZFH_CAM(0x10000)));
    if(a==ZFH_GCC_AHB||a==ZFH_GCC_XO)return;
    if(a>=ZFH_GPIO(0)&&a<ZFH_GPIO(160)) {
        if(write)assert(a==ZFH_GPIO(20)||a==ZFH_GPIO(20)+4||a==ZFH_GPIO(64));
        return;
    }
    if(a==ZFH_CAM(0x15150)||a==ZFH_CAM(0x15120)||
       (a>=ZFH_CAM(0x17000)&&a<=ZFH_CAM(0x17018)))return;
    if(!write&&(a==ZFH_CAM(0x150b0)||a==ZFH_CAM(0x150cc)||gate(a)))return;
    assert(!"forbidden hardware access");
}
static bool mutation(struct model *m)
{if(m->faulted)++m->after_fault;if(++m->writes==m->fail_at){m->faulted=true;return false;}return true;}
static bool rd(void *v,uint64_t a,uint32_t *x)
{struct model *m=v;permitted(a,false);++m->now;*x=*reg(m,a);return true;}
static bool wr(void *v,uint64_t a,uint32_t x)
{
    struct model *m=v;permitted(a,true);++m->now;if(!mutation(m))return false;
    if(gate(a)||a==ZFH_CAM(0x15120)) {
        bool on=(x&1)!=0;if(a==ZFH_CAM(0x15120))on=!on;
        if(a==ZFH_CAM(0x15120))x=on?(x|(1u<<31)):(x&~(1u<<31));
        else x=on?(x&~(1u<<31)):(x|(1u<<31));
    }
    if(a==ZFH_CAM(0x17000))x&=~1u;
    *reg(m,a)=x;return true;
}
static uint64_t now(void *v){return ((struct model *)v)->now;}
static void delay(void *v,uint32_t n){((struct model *)v)->now+=n;}
static bool pmrd(void *v,uint8_t sid,uint16_t r,uint8_t *p,unsigned n,uint32_t timeout)
{
    struct model *m=v;if(timeout<1000)return false;m->now+=1000;
    if(sid==8){if(r==0x100){assert(n==4);memset(p,0,4);p[3]=1;return true;}
        assert(r==0x950&&n==1);*p=m->chip;return true;}
    assert(sid==9&&r+n<sizeof(m->pm));
    if((r&255)==8){assert(n==1);*p=(m->pm[(r&0xff00)+0x46]&0x80)?0x80:0;}
    else memcpy(p,m->pm+r,n);return true;
}
static bool pmwr(void *v,uint8_t sid,uint16_t r,const uint8_t *p,unsigned n,uint32_t timeout)
{
    struct model *m=v;assert(timeout);m->now+=1000;++m->pmwrites;if(!mutation(m))return false;
    if(sid==8){assert(r==0x950&&n==1);m->chip=*p;return true;}
    assert(sid==9&&((r&0xff00)==0x4000||(r&0xff00)==0x4300||(r&0xff00)==0x4400));
    assert(((r&255)==0x40&&n==2)||(((r&255)==0x45||(r&255)==0x46)&&n==1));
    memcpy(m->pm+r,p,n);return true;
}
static int id_read(struct zfh *h,uint8_t rx[2],size_t *n)
{
    struct model *m=h->io.ctx;assert(++m->reads==1);
    assert(*reg(m,ZFH_GPIO(20)+4)&2);assert(*reg(m,ZFH_CAM(0x17018))&1);
    assert(*reg(m,ZFH_CAM(0x17004))==1);
    assert(m->pm[0x4046]&0x80);assert(m->pm[0x4346]&0x80);assert(m->pm[0x4446]&0x80);
    assert((m->pm[0x4040]|m->pm[0x4041]<<8)==1000);
    assert((m->pm[0x4340]|m->pm[0x4341]<<8)==2800);
    assert((m->pm[0x4440]|m->pm[0x4441]<<8)==1800);
    assert(h->p->id.address_7bit==16&&h->p->id.tx[0]==0&&h->p->id.tx[1]==0);
    m->now+=1000;rx[0]=(uint8_t)(m->id>>8);rx[1]=(uint8_t)m->id;*n=m->read_count;return m->read_rc;
}
static void setup(struct model *m,struct zfh *h)
{
    *m=(struct model){.now=100000,.id=0x0842,.read_count=2};
    *reg(m,ZFH_CAM(0x15120))=1;
    for(unsigned i=0;i<6;++i)*reg(m,ZFH_CAM(0x17018+0x1c*i))=1u<<31;
    *reg(m,ZFH_GCC_AHB)=*reg(m,ZFH_GCC_XO)=1u<<31;
    struct zfh_io io={m,rd,wr,now,delay,pmrd,pmwr,NULL};assert(zfb_init(h,&io)==0);++cases;
}
static void restored(struct model *m,struct zfh *h)
{
    assert(!zfb_close(h)&&h->clocks_restored&&!h->poison&&!m->after_fault);
    assert(m->chip==0);for(unsigned i=0;i<sizeof(m->pm);++i)assert(!m->pm[i]);
    for(unsigned i=0;i<h->nrw;++i)assert((*reg(m,h->rw[i].pa)&h->rw[i].mask)==h->rw[i].before);
}
static int start(struct zfh *h,struct zfi_result *r)
{int rc=zfh_pm_qualify(h);if(!rc)rc=zfb_open(h);if(!rc)rc=zfb_run(h,ZFB_PIN_ORDER_TRIAL,id_read,r);return rc;}
int main(void)
{
    struct model m;struct zfh h;struct zfi_result r;
    setup(&m,&h);assert(!start(&h,&r)&&r.id_match&&r.cleanup_complete);restored(&m,&h);unsigned points=m.writes;
    setup(&m,&h);assert(!zfh_pm_qualify(&h)&&!zfb_open(&h));unsigned before=m.writes;
    assert(zfb_run(&h,0,id_read,&r)==ZFI_UNQUALIFIED&&m.writes==before&&!m.reads);restored(&m,&h);
    setup(&m,&h);assert(!start(&h,&r));before=m.writes;
    assert(zfb_run(&h,7071,id_read,&r)==ZFI_UNQUALIFIED&&m.writes==before&&m.reads==1);restored(&m,&h);
    const uint16_t bad[]={0,0xffff,0x4208,0x0766,0x0355};
    for(unsigned i=0;i<5;++i){setup(&m,&h);m.id=bad[i];assert(start(&h,&r)==ZFI_ID_MISMATCH&&!r.id_match);restored(&m,&h);}
    setup(&m,&h);m.read_rc=ZFI_IO;assert(start(&h,&r)==ZFI_IO&&!r.id_match);restored(&m,&h);
    setup(&m,&h);m.read_count=1;assert(start(&h,&r)==ZFI_SHORT);restored(&m,&h);
    setup(&m,&h);m.read_rc=ZFI_UNCERTAIN;assert(start(&h,&r)==ZFI_UNCERTAIN);before=m.writes;
    assert(zfb_close(&h)==ZFI_UNCERTAIN&&h.poison&&m.writes==before);
    setup(&m,&h);*reg(&m,ZFH_GPIO(70))=512;assert(zfb_preflight(&h)==ZFI_BUSY&&!m.writes);
    setup(&m,&h);*reg(&m,ZFH_GPIO(21)+4)=1;assert(zfb_preflight(&h)==ZFI_BUSY&&!m.writes);
    setup(&m,&h);m.pm[0x4146]=0x80;assert(zfh_pm_qualify(&h)==ZFI_BUSY&&!m.writes);
    setup(&m,&h);*reg(&m,ZFH_CAM(0x150b0))=1;assert(zfb_open(&h)==ZFI_BUSY&&!m.reads&&!m.pmwrites);restored(&m,&h);
    setup(&m,&h); /* Restore saved nonzero voltage/mode/enable control bits, not zeros. */
    m.chip=0x40;
    const unsigned rail[]={0x4000,0x4300,0x4400};
    const unsigned mv[]={992,2704,1800};
    for(unsigned i=0;i<3;++i){m.pm[rail[i]+0x40]=(uint8_t)mv[i];m.pm[rail[i]+0x41]=(uint8_t)(mv[i]>>8);
        m.pm[rail[i]+0x45]=0x15;m.pm[rail[i]+0x46]=0x20;}
    uint8_t saved[sizeof(m.pm)];memcpy(saved,m.pm,sizeof(saved));
    assert(!start(&h,&r)&&r.id_match&&r.cleanup_complete&&!zfb_close(&h));
    assert(!memcmp(saved,m.pm,sizeof(saved))&&m.chip==0x40);
    for(unsigned i=1;i<=points;++i) {
        setup(&m,&h);m.fail_at=i;(void)start(&h,&r);(void)zfb_close(&h);
        assert(m.faulted&&h.poison&&!m.after_fault);
    }
    printf("PASS HOST MODEL ONLY: %u cases, %u per-write faults; CCI/PLL access hard-forbidden\n",cases,points);
    return 0;
}
