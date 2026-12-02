/* HOST MODEL ONLY. Model responses are NOT device/CCI/rail qualifications. */
#include "front_hw.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define CAM UINT64_C(0x0ad00000)
#define CCI UINT64_C(0x0ac4f000)
#define GPIO(n) (UINT64_C(0x0f100000)+0x1000u*(n))
struct reg { uint64_t a; uint32_t v; };
struct model {
    struct reg r[300]; unsigned nr, writes, pmwrites, queue_count, starts;
    unsigned fail_at, all_writes, after_fault, scenarios;
    bool faulted, nack, stuck, allones, late_unlock;
    uint32_t irq_clear, queue[5], fifo, version;
    uint8_t pm[0x5000], chip;
    uint64_t now;
};
static unsigned cases;
static uint32_t *reg(struct model *m,uint64_t a)
{
    for(unsigned i=0;i<m->nr;++i)if(m->r[i].a==a)return &m->r[i].v;
    assert(m->nr<300);m->r[m->nr]=(struct reg){a,0};return &m->r[m->nr++].v;
}
static bool gate(uint64_t a)
{
    if(a==0x136004||a==0x136020||a==CAM+0x15134||a==CAM+0x150d0||a==CAM+0x150b0)return true;
    return a>=CAM+0x17018 && a<=CAM+0x170a4 && (a-CAM-0x17018)%0x1c==0;
}
static bool permitted(uint64_t a)
{
    if(a==0x136004||a==0x136020)return true;
    if(a>=CCI && a<CCI+0x1000)return true;
    if(a>=CAM && a<CAM+0x20000)return true;
    return a>=GPIO(0)&&a<GPIO(160);
}
static bool rd(void *v,uint64_t a,uint32_t *x)
{
    struct model *m=v;assert(permitted(a));m->now+=1;
    if(m->allones && a==GPIO(20)){*x=UINT32_MAX;return true;}
    if(a==CCI){*x=m->version;return true;}
    if(a==CCI+0x118){*x=m->fifo;*reg(m,CCI+0x11c)=0;return true;}
    *x=*reg(m,a);return true;
}
static bool mutation(struct model *m)
{
    if(m->faulted)++m->after_fault;
    if(++m->all_writes==m->fail_at){m->faulted=true;return false;}
    return true;
}
static bool wr(void *v,uint64_t a,uint32_t x)
{
    struct model *m=v;assert(permitted(a));m->now+=1;++m->writes;
    /* No other PLL, sensor reset/rail pin, CSI/DMA, or other CCI allowed. */
    assert(!(a>=CAM+0x2000 && a<CAM+0x3000));
    if(a>=GPIO(0))assert(a==GPIO(20)||a==GPIO(20)+4||a==GPIO(64)||a==GPIO(70)||a==GPIO(71));
    if(!mutation(m))return false;
    if(gate(a))x=(x&1)?(x&~(1u<<31)):(x|(1u<<31));
    if(a==CAM+0x15120)x=(x&1)?(x&~(1u<<31)):(x|(1u<<31));
    if(a==CAM+4)*reg(m,CAM)=(*reg(m,CAM)&~(1u<<31))|((x&1)?1u<<31:0);
    if(a==CAM+0x10060||a==CAM+0x15098||a==CAM+0x17000)x&=~1u;
    if(a==CCI+4){
        assert(x==0x3f1);*reg(m,CCI+0xc0c)|=1u<<24;
        *reg(m,CCI+0x404)=0;*reg(m,CCI+0x11c)=0;
    }
    if(a==CCI+0xc08)m->irq_clear=x;
    if(a==CCI+0xc00){assert(x==1);*reg(m,CCI+0xc0c)&=~m->irq_clear;}
    if(a==CCI+0x410){assert(m->queue_count<5);m->queue[m->queue_count++]=x;++*reg(m,CCI+0x404);}
    if(a==CCI+8){
        static const uint32_t words[]={0x101,6,0x2b,0x2a,7};
        assert(x==2 && m->queue_count==5 && memcmp(words,m->queue,sizeof(words))==0);
        ++m->starts;
        if(!m->stuck){
            *reg(m,CCI+0xc0c)|=m->nack?0x10000000u:1u;
            *reg(m,CCI+0x11c)=m->nack?0:1;
            if(!m->late_unlock)*reg(m,CCI+0x404)=0;
        }
    }
    if(a==CCI+0x34){assert(x==1);*reg(m,CCI+0xc0c)|=1u<<25;}
    *reg(m,a)=x;return true;
}
static uint64_t now(void *v){return ((struct model *)v)->now;}
static void delay(void *v,uint32_t n)
{
    struct model *m=v;m->now+=n;
    if(m->late_unlock&&m->starts&&!m->nack&&!m->stuck)*reg(m,CCI+0x404)=0;
}
static bool pmread(void *v,uint8_t sid,uint16_t r,uint8_t *p,unsigned n,uint32_t timeout)
{
    struct model *m=v;assert(timeout && (sid==8||sid==9));
    if(timeout<1000)return false;m->now+=1000;
    if(sid==8){
        if(r==0x100){assert(n==4);memset(p,0,4);p[3]=1;return true;}
        assert(r==0x950&&n==1);*p=m->chip;return true;
    }
    assert(r+n<sizeof(m->pm));
    if((r&255)==8){assert(n==1);*p=(m->pm[(r&0xff00)+0x46]&0x80)?0x80:0;}
    else memcpy(p,m->pm+r,n);
    return true;
}
static bool pmwrite(void *v,uint8_t sid,uint16_t r,const uint8_t *p,unsigned n,uint32_t timeout)
{
    struct model *m=v;assert(timeout);m->now+=1000;++m->pmwrites;
    if(!mutation(m))return false;
    if(sid==8){assert(r==0x950&&n==1);m->chip=*p;return true;}
    assert(sid==9 && ((r&0xff00)==0x4000||(r&0xff00)==0x4300||(r&0xff00)==0x4400));
    assert(((r&255)==0x40&&n==2)||(((r&255)==0x45||(r&255)==0x46)&&n==1));
    memcpy(m->pm+r,p,n);return true;
}
static void setup(struct model *m,struct zfh *h)
{
    *m=(struct model){.now=100000,.version=0x10020009,.fifo=0x00420820};
    *reg(m,CAM+0x15120)=1;
    for(unsigned i=0;i<6;++i)*reg(m,CAM+0x17018+0x1c*i)=1u<<31;
    *reg(m,0x136004)=*reg(m,0x136020)=1u<<31;
    *reg(m,CAM+0x15134)=*reg(m,CAM+0x150d0)=*reg(m,CAM+0x150b0)=1u<<31;
    struct zfh_io io={m,rd,wr,now,delay,pmread,pmwrite,NULL};
    assert(zfh_init(h,&io,ZFI_FRONT_MAIN)==0);++cases;
}
static int sensor(struct zfh *h,struct zfi_session *s)
{
    struct zfi_ops o=zfh_sensor_ops(h);assert(zfi_init(s,&o)==0);
    return zfi_run(s,ZFI_FRONT_MAIN);
}
static void restored(struct model *m,struct zfh *h)
{
    assert(zfh_close(h)==0 && h->clocks_restored && !h->poison);
    assert(m->chip==0 && !m->after_fault);
    for(unsigned i=0;i<sizeof(m->pm);++i)assert(!m->pm[i]);
    for(unsigned i=0;i<h->nrw;++i)assert((*reg(m,h->rw[i].pa)&h->rw[i].mask)==h->rw[i].before);
    assert(*reg(m,CCI+0xc04)==0 && *reg(m,CCI+0xc10)==0);
    assert(*reg(m,CCI+0xc0c)==0 && *reg(m,CCI+0x404)==0 && *reg(m,CCI+0x11c)==0);
}
int main(void)
{
    struct model m;struct zfh h;struct zfi_session s;
    setup(&m,&h);assert(zfh_survey(&h)==0&&!m.writes&&!m.pmwrites);
    assert(zfh_preflight(&h)==0);m.allones=true;assert(zfh_preflight(&h)==ZFI_IO&&!m.writes);
    setup(&m,&h);*reg(&m,GPIO(21)+4)=1;assert(zfh_preflight(&h)==ZFI_BUSY&&!m.writes);
    setup(&m,&h);assert(zfh_init(&h,&h.io,ZFI_FRONT_AUX)==ZFI_ARGUMENT);
    setup(&m,&h);assert(zfh_pm_qualify(&h)==0);assert(zfh_open(&h,0)==0);
    assert(sensor(&h,&s)==ZFI_UNQUALIFIED&&!m.pmwrites&&!m.starts);restored(&m,&h);
    setup(&m,&h);assert(zfh_open(&h,0x12345678)==ZFI_UNQUALIFIED);assert(!m.pmwrites&&!m.starts);restored(&m,&h);
    setup(&m,&h);m.pm[0x4146]=0x80;assert(zfh_pm_qualify(&h)==ZFI_BUSY&&!m.pmwrites&&!m.writes);
    setup(&m,&h);assert(zfh_open(&h,m.version)==0);assert(sensor(&h,&s)==0);
    assert(s.result.id_match&&s.result.cleanup_complete&&m.starts==1);restored(&m,&h);
    unsigned total=m.all_writes;
    setup(&m,&h);m.late_unlock=true;assert(zfh_open(&h,m.version)==0);assert(sensor(&h,&s)==0);restored(&m,&h);
    setup(&m,&h);m.fifo=0x00076620;assert(zfh_open(&h,m.version)==0);
    assert(sensor(&h,&s)==ZFI_ID_MISMATCH&&!s.result.id_match);restored(&m,&h);
    setup(&m,&h);m.nack=true;assert(zfh_open(&h,m.version)==0);
    assert(sensor(&h,&s)==ZFI_IO&&!s.result.id_match);restored(&m,&h);
    setup(&m,&h);m.stuck=true;assert(zfh_open(&h,m.version)==0);
    assert(sensor(&h,&s)==ZFI_IO&&!s.result.id_match);restored(&m,&h);
    /* Every mutating MMIO/PMIC callback may fail after an ambiguous write. */
    for(unsigned i=1;i<=total;++i){
        setup(&m,&h);m.fail_at=i;
        if(zfh_open(&h,m.version)==0)(void)sensor(&h,&s);
        (void)zfh_close(&h);
        assert(m.faulted && h.poison && !m.after_fault);
    }
    printf("PASS HOST MODEL ONLY: %u scenarios; %u per-write fault points; no hardware proof\n",cases,total);
    return 0;
}
