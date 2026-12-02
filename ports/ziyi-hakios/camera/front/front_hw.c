/* SPDX-License-Identifier: GPL-2.0-only
 * Clock/CCI/PM8008 layouts from pinned MiCode 24856283; see WRITE-AUDIT.txt.
 * Independent front-only adaptation of native IMX766 clocks/PM8008 patterns.
 */
#include "front_hw.h"
#define ZFH_CAM(o) (UINT64_C(0x0ad00000)+(o))
#define ZFH_GPIO(n) (UINT64_C(0x0f100000)+UINT64_C(0x1000)*(n))
#define ZFH_GCC_AHB UINT64_C(0x00136004)
#define ZFH_GCC_XO UINT64_C(0x00136020)

static void zfh_log(struct zfh *h,const char *s,uint64_t a,uint64_t b)
{ if(h->io.log) h->io.log(h->io.ctx,s,a,b); }
static bool zfh_rd(struct zfh *h,uint64_t a,uint32_t *v)
{
    if((a&3u) || !h->io.read32(h->io.ctx,a,v)) {h->error=ZFI_IO;return false;}
    return true;
}
static bool zfh_wr(struct zfh *h,uint64_t a,uint32_t v)
{
    if(h->poison || (a&3u) || !h->io.write32(h->io.ctx,a,v)) {
        h->error=ZFI_UNCERTAIN; h->poison=true; return false;
    }
    return true;
}
static bool zfh_delay(struct zfh *h,uint32_t us)
{
    uint64_t before=h->io.now_us(h->io.ctx),after;
    if(before<h->last_time) goto fault;
    h->io.delay_us(h->io.ctx,us);after=h->io.now_us(h->io.ctx);
    if(after<before || after-before<us) goto fault;
    h->last_time=after;return true;
fault:h->clock_fault=h->poison=true;h->error=ZFI_CLOCK;return false;
}
static bool zfh_wait(struct zfh *h,uint64_t a,uint32_t mask,uint32_t want,unsigned count)
{
    for(unsigned i=0;i<count;++i) {
        uint32_t v;if(!zfh_rd(h,a,&v))return false;
        if(v!=UINT32_MAX && (v&mask)==want)return true;
        if(!zfh_delay(h,1))return false;
    }
    zfh_log(h,"wait.timeout",a,want);h->error=ZFI_TIMEOUT;return false;
}
static bool zfh_sane(struct zfh *h,uint64_t a,uint32_t *v)
{ return zfh_rd(h,a,v) && *v!=UINT32_MAX; }
/* Every call site is a fixed register/mask. Journal before first write. */
static bool zfh_put(struct zfh *h,uint64_t a,uint32_t mask,uint32_t value)
{
    unsigned i;uint32_t now,back;
    if(!zfh_sane(h,a,&now))return false;
    for(i=0;i<h->nrw;++i)if(h->rw[i].pa==a)break;
    if(i==h->nrw) {
        if(i==ZFH_MAX_RW){h->error=ZFI_ARGUMENT;return false;}
        h->rw[i]=(struct zfh_rw){.pa=a,.mask=mask,.before=now&mask,.last=now&mask};++h->nrw;
    }
    struct zfh_rw *r=&h->rw[i];
    if(r->mask!=mask || (now&mask)!=r->last){h->error=ZFI_UNCERTAIN;h->poison=true;return false;}
    if((value&mask)==r->last)return true;
    r->touched=true;
    if(!zfh_wr(h,a,(now&~mask)|(value&mask)) || !zfh_rd(h,a,&back))return false;
    r->last=value&mask;
    if((back&mask)!=r->last){h->error=ZFI_UNCERTAIN;h->poison=true;return false;}
    return true;
}
static bool zfh_gate(struct zfh *h,uint32_t off,bool on)
{return zfh_put(h,ZFH_CAM(off),1u,on?1u:0u) && zfh_wait(h,ZFH_CAM(off),1u<<31,on?0u:1u<<31,1000);}

/* RCG M/N/D are low8; CFG mask from clk-rcg2.c __clk_rcg2_configure(). */
static bool zfh_rcg_update(struct zfh *h,struct zfh_rcg *r,const uint32_t v[4])
{
    static const uint32_t offs[4]={4,8,12,16},mask[4]={0x10371f,255,255,255};
    uint32_t cmd,now,back;
    if(!zfh_sane(h,ZFH_CAM(r->cmd),&cmd) || (cmd&1u)){h->error=ZFI_BUSY;return false;}
    if(!r->saved) {
        for(unsigned i=0;i<4;++i) {
            if(!zfh_sane(h,ZFH_CAM(r->cmd+offs[i]),&now))return false;
            r->before[i]=r->last[i]=now&mask[i];
        }
        r->saved=true;
    }
    /* M/N/D then CFG, no fractional field truncation or donor PLL substitution. */
    for(unsigned n=0;n<4;++n) {
        unsigned i=(n+1u)%4u;
        if(!zfh_rd(h,ZFH_CAM(r->cmd+offs[i]),&now) || (now&mask[i])!=r->last[i])goto stale;
        if((v[i]&mask[i])==r->last[i])continue;
        r->touched=true;
        if(!zfh_wr(h,ZFH_CAM(r->cmd+offs[i]),(now&~mask[i])|(v[i]&mask[i])))return false;
        r->last[i]=v[i]&mask[i];
        if(!zfh_rd(h,ZFH_CAM(r->cmd+offs[i]),&back) || (back&mask[i])!=r->last[i])goto stale;
    }
    if(!zfh_wr(h,ZFH_CAM(r->cmd),cmd|1u) || !zfh_wait(h,ZFH_CAM(r->cmd),1,0,1000))return false;
    return true;
stale:h->error=ZFI_UNCERTAIN;h->poison=true;return false;
}
static bool zfh_plls(struct zfh *h)
{
    uint32_t mode,op,user,mode0=0;
    /* Cold-only. A PLL already running/FSM-controlled is not ours to rewrite. */
    for(unsigned i=0;i<2;++i) {
        uint32_t base=i?0x2000u:0u, uoff=i?0x14u:0x18u;
        if(!zfh_sane(h,ZFH_CAM(base),&mode) || !zfh_sane(h,ZFH_CAM(base+4),&op) ||
           !zfh_sane(h,ZFH_CAM(base+uoff),&user))return false;
        if((mode&1u) || op || (user&(1u<<(i?21:25)))){h->error=ZFI_BUSY;return false;}
        if(!i)mode0=(mode&6u)|4u;
    }
    /* Lucid EVO PLL0 1200MHz, qualified native main RX configuration. */
    if(!zfh_put(h,ZFH_CAM(0x10),UINT32_MAX,0x0044003e) ||
       !zfh_put(h,ZFH_CAM(0x14),UINT32_MAX,0x8000) ||
       !zfh_put(h,ZFH_CAM(0x20),UINT32_MAX,0x20485699) ||
       !zfh_put(h,ZFH_CAM(0x24),UINT32_MAX,0x00182261) ||
       !zfh_put(h,ZFH_CAM(0x28),UINT32_MAX,0x32aa299c) ||
       !zfh_put(h,ZFH_CAM(0x18),UINT32_MAX,0x8401) ||
       !zfh_put(h,ZFH_CAM(0x1c),UINT32_MAX,0x805) ||
       !zfh_put(h,ZFH_CAM(0),7u,mode0) || !zfh_put(h,ZFH_CAM(4),1u,1u) ||
       !zfh_wait(h,ZFH_CAM(0),1u<<31,1u<<31,1000) ||
       !zfh_put(h,ZFH_CAM(0x18),UINT32_MAX,0x8407) || !zfh_put(h,ZFH_CAM(0),7u,mode0|1u))return false;
    /* Rivian EVO PLL2 uses DIFFERENT offsets; no alpha register at +0x14. */
    if(!zfh_put(h,ZFH_CAM(0x201c),UINT32_MAX,0x90008820) ||
       !zfh_put(h,ZFH_CAM(0x2020),UINT32_MAX,0x00890263) ||
       !zfh_put(h,ZFH_CAM(0x2024),UINT32_MAX,0x217) ||
       !zfh_put(h,ZFH_CAM(0x2010),UINT32_MAX,0x32) ||
       !zfh_put(h,ZFH_CAM(0x2014),UINT32_MAX,1) ||
       !zfh_put(h,ZFH_CAM(0x2000),7u,6u) || !zfh_put(h,ZFH_CAM(0x2004),1u,1u) ||
       !zfh_wait(h,ZFH_CAM(0x2000),1u<<31,1u<<31,1000) ||
       !zfh_put(h,ZFH_CAM(0x2014),UINT32_MAX,7) || !zfh_put(h,ZFH_CAM(0x2000),7u,7u))return false;
    return true;
}
static bool zfh_cci_idle(struct zfh *h)
{
    uint32_t v;
    for(unsigned m=0;m<2;++m) {
        if(!zfh_rd(h,h->p->cci_pa+0x11cu+0x100u*m,&v) || v)return false;
        for(unsigned q=0;q<2;++q)
            if(!zfh_rd(h,h->p->cci_pa+0x304u+0x200u*m+0x100u*q,&v) || v)return false;
    }
    return true;
}
static bool zfh_cci_clear(struct zfh *h,uint32_t bits)
{
    return zfh_wr(h,h->p->cci_pa+0xc08u,bits) && zfh_wr(h,h->p->cci_pa+0xc00u,1);
}
static bool zfh_cci_reset(struct zfh *h)
{
    uint32_t irq;uint32_t mask=h->p->cci_master?0x3f001u:0x3f1u;
    h->cci_active=true; /* ambiguous reset completion retains clocks */
    if(!zfh_wr(h,h->p->cci_pa+4,mask) ||
       !zfh_wait(h,h->p->cci_pa+0xc0c,1u<<24,1u<<24,1000))return false;
    if(!zfh_rd(h,h->p->cci_pa+0xc0c,&irq) || (irq&~(1u<<24)))return false;
    if(!zfh_cci_clear(h,1u<<24) || !zfh_cci_idle(h))return false;
    h->cci_active=false;return true;
}
static bool zfh_cci_prepare(struct zfh *h)
{
    const struct zfi_profile *p=h->p;uint32_t irq0,irq1;
    if(!zfh_sane(h,p->cci_pa,&h->cci_version) || !h->cci_version)return false;
    zfh_log(h,"cci.version",p->cci_pa,h->cci_version);
    /* Stage2 version discovery is real observation, not a guessed revision. */
    if(h->expected_cci_version && h->cci_version!=h->expected_cci_version){h->error=ZFI_UNQUALIFIED;return false;}
    if(!zfh_rd(h,p->cci_pa+0xc0c,&irq0) || !zfh_rd(h,p->cci_pa+0xc18,&irq1) ||
       irq0 || irq1 || !zfh_cci_idle(h)){h->error=ZFI_BUSY;return false;}
    for(unsigned i=0;i<5;++i)
        if(!zfh_rd(h,p->cci_pa+0x100u+0x100u*p->cci_master+4u*i,&h->timing_before[i]))return false;
    if(!zfh_rd(h,p->cci_pa+0xc04,&h->mask_before[0]) || !zfh_rd(h,p->cci_pa+0xc10,&h->mask_before[1]))return false;
    if(h->mask_before[0] || h->mask_before[1]){h->error=ZFI_BUSY;return false;}
    h->cci_saved=h->cci_touched=true;
    /* Selected master only. No full-controller reset; no other master commands. */
    if(!zfh_wr(h,p->cci_pa+0xc04,(1u<<24)|(p->cci_master?0x60ee7000u:0x18000ee7u)) ||
       !zfh_cci_reset(h))return false;
    static const uint32_t timing[2][5]={
        {0x00100016,0x00110012,0x0010000f,0x18,0x33}, /* DT fast_plus */
        {0x00260038,0x00280028,0x00160023,0x3e,0x63}  /* DT fast */
    };
    for(unsigned i=0;i<5;++i) {
        h->timing_last[i]=timing[p->role==ZFI_FRONT_AUX][i];
        if(!zfh_wr(h,p->cci_pa+0x100u+0x100u*p->cci_master+4u*i,h->timing_last[i]))return false;
    }
    return true;
}
static bool zfh_pmread(struct zfh *h,uint8_t sid,uint16_t reg,uint8_t *v,unsigned n)
{
    uint64_t now=h->io.now_us(h->io.ctx);
    if(now>=h->pm_deadline){h->error=ZFI_TIMEOUT;return false;}
    uint32_t us=(uint32_t)((h->pm_deadline-now)>3000?3000:h->pm_deadline-now);
    if(!h->io.pm_read(h->io.ctx,sid,reg,v,n,us)){h->error=ZFI_IO;return false;}return true;
}
static bool zfh_pmwrite(struct zfh *h,uint8_t sid,uint16_t reg,const uint8_t *v,unsigned n)
{
    uint8_t got[2]={0};bool allowed=(sid==8 && reg==0x950 && n==1);
    for(unsigned i=0;i<3;++i)if(sid==9 && h->ldo[i].saved) {
        uint16_t b=h->ldo[i].base;
        if((reg==b+0x40 && n==2) || ((reg==b+0x45 || reg==b+0x46) && n==1))allowed=true;
    }
    if(!allowed || h->poison){h->error=ZFI_ARGUMENT;return false;}
    uint64_t now=h->io.now_us(h->io.ctx);
    if(now>=h->pm_deadline){h->error=ZFI_TIMEOUT;return false;}
    uint32_t us=(uint32_t)((h->pm_deadline-now)>3000?3000:h->pm_deadline-now);
    if(!h->io.pm_write(h->io.ctx,sid,reg,v,n,us) || !zfh_pmread(h,sid,reg,got,n))goto uncertain;
    for(unsigned i=0;i<n;++i)if(got[i]!=v[i])goto uncertain;
    return true;
uncertain:h->poison=true;h->error=ZFI_UNCERTAIN;return false;
}
static bool zfh_pm_snapshot(struct zfh *h)
{
    uint8_t rev[4],enabled;
    if(!zfh_pmread(h,8,0x100,rev,4) || rev[0] || rev[1] || rev[2] || rev[3]!=1)return false;
    /* Refuse ALL live LDOs, including non-selected rails, without writing them. */
    for(unsigned i=0;i<7;++i) {
        if(!zfh_pmread(h,9,(uint16_t)(0x4046u+0x100u*i),&enabled,1))return false;
        zfh_log(h,"pm.ldo.enable",i+1u,enabled);
        if(enabled&0x80){h->error=ZFI_BUSY;return false;}
    }
    if(!zfh_pmread(h,8,0x950,&h->chip_before,1)||h->chip_before==255)return false;
    h->chip_last=h->chip_before;h->chip_saved=true;
    for(unsigned i=0;i<h->p->rail_count;++i) {
        struct zfh_ldo *l=&h->ldo[i];l->base=(uint16_t)h->p->rails[i].pm_base;
        if(!zfh_pmread(h,9,(uint16_t)(l->base+0x40),l->before,2) ||
           !zfh_pmread(h,9,(uint16_t)(l->base+0x45),&l->before[2],1) ||
           !zfh_pmread(h,9,(uint16_t)(l->base+0x46),&l->before[3],1))return false;
        for(unsigned k=0;k<4;++k)l->last[k]=l->before[k];l->saved=true;
    }
    return true;
}
int zfh_pm_qualify(struct zfh *h)
{
    if(!h||!h->initialized||h->poison)return ZFI_ARGUMENT;
    h->pm_deadline=h->io.now_us(h->io.ctx)+100000;
    return zfh_pm_snapshot(h)?ZFI_OK:(h->error?h->error:ZFI_UNQUALIFIED);
}
int zfh_init(struct zfh *h,const struct zfh_io *o,enum zfi_role role)
{
    const struct zfi_profile *p=zfi_profile(role);
    if(!h||!o||!p||!o->read32||!o->write32||!o->now_us||!o->delay_us||!o->pm_read||!o->pm_write)return ZFI_ARGUMENT;
    *h=(struct zfh){.io=*o,.p=p,.initialized=true};h->last_time=o->now_us(o->ctx);
    h->rcg[0].cmd=0x10060;h->rcg[1].cmd=p->cci_controller?0x150b4u:0x15098u;h->rcg[2].cmd=p->mclk_cmd;
    return ZFI_OK;
}
int zfh_survey(struct zfh *h)
{
    uint32_t ahb,xo,v;
    if(!h||!h->initialized||h->opened)return ZFI_ARGUMENT;
    if(!zfh_rd(h,ZFH_GCC_AHB,&ahb)||!zfh_rd(h,ZFH_GCC_XO,&xo))return ZFI_IO;
    zfh_log(h,"ro.gcc.ahb_xo",ahb,xo);
    unsigned pins[4]={h->p->pin_pair[0],h->p->pin_pair[1],h->p->mclk_gpio,h->p->reset_gpio};
    for(unsigned i=0;i<4;++i)for(unsigned r=0;r<2;++r) {
        uint64_t a=ZFH_GPIO(pins[i])+4u*r;if(!zfh_rd(h,a,&v))return ZFI_IO;zfh_log(h,"ro.pin",a,v);
    }
    if(!(ahb&1)||!(xo&1)||(ahb&(1u<<31))||(xo&(1u<<31))) {
        zfh_log(h,"ro.skip_gated_camcc",ZFH_GCC_AHB,ZFH_GCC_XO);return ZFI_OK;
    }
    static const uint32_t off[]={0x15120,0x15150,0x150b0,0x150cc,0x17018,0x17088,0,4,0x2000,0x2004};
    for(unsigned i=0;i<sizeof(off)/sizeof(off[0]);++i) {
        if(!zfh_rd(h,ZFH_CAM(off[i]),&v))return ZFI_IO;zfh_log(h,"ro.camcc",ZFH_CAM(off[i]),v);
    }
    /* CCI aperture is not probed merely because its physical address is known. */
    zfh_log(h,"ro.cci_requires_stage2_clock_qualification",h->p->cci_pa,h->p->cci_master);
    return ZFI_OK;
}
int zfh_open(struct zfh *h,uint32_t expected)
{
    uint32_t v;const struct zfi_profile *p;
    if(!h||!h->initialized||h->opened||h->poison)return ZFI_ARGUMENT;
    p=h->p;h->expected_cci_version=expected;h->opened=true;
    h->pm_deadline=h->io.now_us(h->io.ctx)+250000;
    /* No unrelated camera reset/rail pin is changed: read/reject active states. */
    static const unsigned other_gpio[]={20,21,78,79,80,60,99,62,69};
    for(unsigned i=0;i<sizeof(other_gpio)/sizeof(other_gpio[0]);++i) {
        uint32_t cfg,io;
        if(!zfh_sane(h,ZFH_GPIO(other_gpio[i]),&cfg)||!zfh_sane(h,ZFH_GPIO(other_gpio[i])+4,&io))goto fail;
        if(((cfg&512u)?(io&2u):(io&1u))!=0){h->error=ZFI_BUSY;goto fail;}
    }
    if(!zfh_put(h,ZFH_GCC_AHB,1,1)||!zfh_wait(h,ZFH_GCC_AHB,1u<<31,0,1000)||
       !zfh_put(h,ZFH_GCC_XO,1,1)||!zfh_wait(h,ZFH_GCC_XO,1u<<31,0,1000))goto fail;
    /* All MCLK and both CCI branches must be off before any controller change. */
    for(unsigned i=0;i<6;++i) {
        if(!zfh_sane(h,ZFH_CAM(0x17018u+0x1cu*i),&v)|| (v&1u)){h->error=ZFI_BUSY;goto fail;}
    }
    for(unsigned i=0;i<2;++i) {
        if(!zfh_sane(h,ZFH_CAM(0x150b0u+0x1cu*i),&v)||(v&1u)){h->error=ZFI_BUSY;goto fail;}
    }
    if(!zfh_put(h,ZFH_CAM(0x15150),1,1)||!zfh_put(h,ZFH_CAM(0x15120),1,0)||
       !zfh_wait(h,ZFH_CAM(0x15120),1u<<31,1u<<31,1000)||!zfh_plls(h))goto fail;
    {const uint32_t slow[4]={0x20e,0,0,0},cci[4]={0x21f,0,0,0},clk[4]={0x2501,1,0xce,0xcd};
     if(!zfh_rcg_update(h,&h->rcg[0],slow)||!zfh_rcg_update(h,&h->rcg[1],cci)||!zfh_rcg_update(h,&h->rcg[2],clk))goto fail;}
    if(!zfh_gate(h,0x15134,true)||!zfh_gate(h,0x150d0,true)||
       !zfh_gate(h,p->cci_controller?0x150ccu:0x150b0u,true))goto fail;
    /* Exact active CCI pinctrl: mux1, pull-up, 2mA. No SDA/SCL permutation. */
    for(unsigned i=0;i<2;++i)if(!zfh_put(h,ZFH_GPIO(p->pin_pair[i]),0x3ff,7u))goto fail;
    if(!zfh_cci_prepare(h)||!zfh_pm_snapshot(h))goto fail;
    h->sensor_ready=expected!=0;zfh_log(h,"infrastructure.ready_id_armed",h->cci_version,h->sensor_ready);
    return ZFI_OK;
fail:if(!h->error)h->error=ZFI_UNQUALIFIED;
    if(h->cci_active)h->poison=true;
    return h->error;
}

static int zfh_acquire(void *v,const struct zfi_profile *p,uint32_t timeout)
{
    struct zfh *h=v;(void)timeout;
    if(p!=h->p||!h->sensor_ready||h->sensor_lease||h->poison)return ZFI_UNQUALIFIED;
    h->sensor_lease=true;return ZFI_OK;
}
static void zfh_release(void *v,bool poison)
{struct zfh *h=v;h->sensor_lease=false;if(poison)h->poison=true;}
static int zfh_qualify(void *v,const struct zfi_profile *p,struct zfi_qualification *q,uint32_t timeout)
{
    struct zfh *h=v;(void)timeout;
    if(!h->sensor_ready||h->poison||p!=h->p)return ZFI_UNQUALIFIED;
    *q=(struct zfi_qualification){p,ZFI_REQUIRED_PROOFS};return ZFI_OK;
}
static int zfh_prepare_sensor(void *v,const struct zfi_profile *p,uint32_t timeout)
{
    struct zfh *h=v;(void)timeout;
    return zfh_put(h,ZFH_GPIO(p->reset_gpio)+4,2,0)&&zfh_put(h,ZFH_GPIO(p->reset_gpio),0x3ff,512)?ZFI_OK:h->error;
}
static int zfh_power_sensor(void *v,const struct zfi_profile *p,const struct zfi_step *s,uint32_t timeout)
{
    struct zfh *h=v;uint8_t a[2],status;unsigned i;
    h->pm_deadline=h->io.now_us(h->io.ctx)+timeout;
    if(p!=h->p||h->poison)return ZFI_UNCERTAIN;
    if(s->kind==ZFI_RESET)return zfh_put(h,ZFH_GPIO(p->reset_gpio)+4,2,s->value?2u:0u)?ZFI_OK:h->error;
    if(s->kind==ZFI_MCLK) {
        if(s->value && s->value!=19200000)return ZFI_ARGUMENT;
        if(!zfh_put(h,ZFH_GPIO(p->mclk_gpio),0x3ff,s->value?0x84u:0x85u)||
           !zfh_gate(h,p->mclk_branch,s->value!=0))return h->error;
        return ZFI_OK;
    }
    for(i=0;i<p->rail_count;++i)if(p->rails[i].kind==s->kind)break;
    if(i==p->rail_count||s->value>1)return ZFI_ARGUMENT;
    struct zfh_ldo *l=&h->ldo[i];
    if(!l->saved)return ZFI_UNQUALIFIED;
    l->touched=true;
    if(s->value) {
        if(!(h->chip_last&1)) {
            h->chip_touched=true;a[0]=(uint8_t)(h->chip_last|1u);
            if(!zfh_pmwrite(h,8,0x950,a,1))return h->error;h->chip_last=a[0];
        }
        uint32_t mv=((p->rails[i].microvolts+7999u)/8000u)*8u;
        a[0]=(uint8_t)mv;a[1]=(uint8_t)(mv>>8);
        if(!zfh_pmwrite(h,9,(uint16_t)(l->base+0x40),a,2))return h->error;
        l->last[0]=a[0];l->last[1]=a[1];a[0]=(uint8_t)((l->last[2]&~7u)|7u);
        if(!zfh_pmwrite(h,9,(uint16_t)(l->base+0x45),a,1))return h->error;l->last[2]=a[0];
        a[0]=(uint8_t)(l->last[3]|0x80u);
    } else a[0]=(uint8_t)(l->last[3]&~0x80u);
    if(!zfh_pmwrite(h,9,(uint16_t)(l->base+0x46),a,1))return h->error;l->last[3]=a[0];
    if(!s->value)return ZFI_OK;
    for(unsigned n=0;n<10;++n) {
        if(!zfh_delay(h,600)||!zfh_pmread(h,9,(uint16_t)(l->base+8),&status,1))return h->error;
        if(status==255 || (status&0x20u)){h->error=ZFI_IO;return ZFI_IO;}
        if(status&0x80)return ZFI_OK;
    }
    return ZFI_TIMEOUT;
}
static int zfh_pause_sensor(void *v,uint32_t us)
{struct zfh *h=v;return zfh_delay(h,us)?ZFI_OK:h->error;}
static uint64_t zfh_sensor_now(void *v)
{struct zfh *h=v;return h->io.now_us(h->io.ctx);}

static bool zfh_cci_abort(struct zfh *h)
{
    uint32_t bit=h->p->cci_master?1u<<26:1u<<25,irq;
    if(!zfh_wr(h,h->p->cci_pa+0x34,1u<<h->p->cci_master) ||
       !zfh_wait(h,h->p->cci_pa+0xc0c,bit,bit,1000) ||
       !zfh_rd(h,h->p->cci_pa+0xc0c,&irq))return false;
    uint32_t owned=(h->p->cci_master?0x60ee7000u:0x18000ee7u)|bit;
    if(irq&~owned)return false;
    if(!zfh_cci_clear(h,irq&owned))return false;
    return zfh_cci_reset(h);
}
static int zfh_read_sensor(void *v,const struct zfi_profile *p,const struct zfi_read_contract *r,
                           uint8_t rx[2],size_t *n,uint32_t timeout)
{
    struct zfh *h=v;uint32_t w[5],irq,level,word;uint32_t q=0x400u+p->cci_master*0x200u;
    uint32_t done=p->cci_master?0x1000u:1u,errors=p->cci_master?0x60ee6000u:0x18000ee6u;
    *n=0;
    if(p!=h->p||r!=&p->id||timeout<4500||h->poison||!zfh_cci_idle(h))return ZFI_UNQUALIFIED;
    if(zfi_cci_id_plan(p->role,w))return ZFI_ARGUMENT;
    if(!zfh_rd(h,p->cci_pa+0xc0c,&irq)||irq)return ZFI_BUSY;
    h->cci_active=true; /* includes partially enqueued words */
    for(unsigned i=0;i<5;++i)if(!zfh_wr(h,p->cci_pa+q+0x10,w[i]))goto uncertain;
    if(!zfh_rd(h,p->cci_pa+q+4,&level)||level!=5)goto abort;
    if(!zfh_wr(h,p->cci_pa+q,5)||!zfh_wr(h,p->cci_pa+8,1u<<(p->cci_master*2u+1u)))goto uncertain;
    for(unsigned i=0;i<1500;++i) {
        if(!zfh_rd(h,p->cci_pa+0xc0c,&irq))goto uncertain;h->cci_irq=irq;
        if(irq&errors)goto abort;
        if(irq&~done)goto uncertain; /* another master's evidence is not cleared */
        if(irq&done) {
            if(!zfh_rd(h,p->cci_pa+0x11cu+p->cci_master*0x100u,&level)||level!=1)goto abort;
            if(!zfh_rd(h,p->cci_pa+0x118u+p->cci_master*0x100u,&word))goto uncertain;
            h->cci_fifo=word;h->cci_sid=word&255u; /* first FIFO byte is metadata, not ID */
            rx[0]=(uint8_t)(word>>8);rx[1]=(uint8_t)(word>>16);*n=2;
            if(!zfh_cci_clear(h,done)||!zfh_cci_idle(h))goto abort;
            /* Discard our exec count; never replay a queued transaction at teardown. */
            if(!zfh_wr(h,p->cci_pa+q,0))goto uncertain;
            h->cci_active=false;return ZFI_OK;
        }
        if(!zfh_delay(h,1))goto uncertain;
    }
abort:
    if(zfh_cci_abort(h)){h->error=ZFI_IO;return ZFI_IO;}
uncertain:h->poison=true;h->error=ZFI_UNCERTAIN;return ZFI_UNCERTAIN;
}
static int zfh_finish_sensor(void *v,const struct zfi_profile *p,bool writes,uint32_t kinds,bool *restored,uint32_t timeout)
{
    struct zfh *h=v;(void)kinds;*restored=false;
    h->pm_deadline=h->io.now_us(h->io.ctx)+timeout;
    if(!writes||h->poison||h->cci_active||p!=h->p)return ZFI_UNCERTAIN;
    for(unsigned i=0;i<3;++i) {
        struct zfh_ldo *l=&h->ldo[i];uint8_t now[4];
        if(!l->touched)continue;
        if(!zfh_pmread(h,9,(uint16_t)(l->base+0x40),now,2)||
           !zfh_pmread(h,9,(uint16_t)(l->base+0x45),&now[2],1)||
           !zfh_pmread(h,9,(uint16_t)(l->base+0x46),&now[3],1))return h->error;
        for(unsigned k=0;k<4;++k)if(now[k]!=l->last[k]){h->poison=true;return ZFI_UNCERTAIN;}
        if(!zfh_pmwrite(h,9,(uint16_t)(l->base+0x46),&l->before[3],1)||
           !zfh_pmwrite(h,9,(uint16_t)(l->base+0x40),l->before,2)||
           !zfh_pmwrite(h,9,(uint16_t)(l->base+0x45),&l->before[2],1))return h->error;
        l->touched=false;
    }
    if(h->chip_touched && !zfh_pmwrite(h,8,0x950,&h->chip_before,1))return h->error;
    h->chip_touched=false;
    for(unsigned n=h->nrw;n>0;--n) {
        struct zfh_rw *r=&h->rw[n-1];
        if(r->pa==ZFH_GPIO(p->reset_gpio)||r->pa==ZFH_GPIO(p->reset_gpio)+4||
           r->pa==ZFH_GPIO(p->mclk_gpio)||r->pa==ZFH_CAM(p->mclk_branch))
            if(!zfh_put(h,r->pa,r->mask,r->before))return h->error;
    }
    h->sensor_restored=true;*restored=true;return ZFI_OK;
}
struct zfi_ops zfh_sensor_ops(struct zfh *h)
{
    return (struct zfi_ops){.ctx=h,.now_us=zfh_sensor_now,.acquire=zfh_acquire,.release=zfh_release,
        .qualify=zfh_qualify,.prepare=zfh_prepare_sensor,.power=zfh_power_sensor,.delay_us=zfh_pause_sensor,
        .read_id=zfh_read_sensor,.finish=zfh_finish_sensor};
}
int zfh_close(struct zfh *h)
{
    uint32_t back;
    if(!h||!h->initialized)return ZFI_ARGUMENT;
    if(h->poison||h->cci_active||h->sensor_lease)return ZFI_UNCERTAIN;
    if(!h->opened)return ZFI_OK;
    for(unsigned i=0;i<3;++i)if(h->ldo[i].touched)return ZFI_RESTORE;
    if(h->chip_touched)return ZFI_RESTORE;
    /* CCI config restored while clocked; never write status/READ_DATA snapshots. */
    if(h->cci_saved) {
        if(!zfh_cci_idle(h))goto bad;
        for(unsigned i=0;i<5;++i) {
            uint64_t a=h->p->cci_pa+0x100u+0x100u*h->p->cci_master+4u*i;
            if(!zfh_wr(h,a,h->timing_before[i])||!zfh_rd(h,a,&back)||back!=h->timing_before[i])goto bad;
        }
        if(!zfh_wr(h,h->p->cci_pa+0xc04,h->mask_before[0])||!zfh_wr(h,h->p->cci_pa+0xc10,h->mask_before[1]))goto bad;
    }
    /* Gate selected outputs before changing any parent/MND. */
    if(h->sensor_ready && !zfh_gate(h,h->p->mclk_branch,false))goto bad;
    for(unsigned n=h->nrw;n>0;--n) {
        struct zfh_rw *r=&h->rw[n-1];
        if(r->pa==ZFH_CAM(0x15134)||r->pa==ZFH_CAM(0x150d0)||
           r->pa==ZFH_CAM(h->p->cci_controller?0x150ccu:0x150b0u)) {
            if(!zfh_put(h,r->pa,r->mask,r->before))goto bad;
        }
    }
    for(unsigned n=3;n>0;--n) {
        struct zfh_rcg *r=&h->rcg[n-1];if(r->touched && !zfh_rcg_update(h,r,r->before))goto bad;
    }
    /* Both PLL outputs/run bits OFF before restoring their coefficient words. */
    for(unsigned n=0;n<h->nrw;++n)if(h->rw[n].pa==ZFH_CAM(0)||h->rw[n].pa==ZFH_CAM(0x2000)) {
        if(!zfh_put(h,h->rw[n].pa,7,h->rw[n].last&~1u)||!zfh_put(h,h->rw[n].pa+4,1,0))goto bad;
    }
    for(unsigned n=h->nrw;n>0;--n) {
        struct zfh_rw *r=&h->rw[n-1];if(!r->touched)continue;
        if(!zfh_put(h,r->pa,r->mask,r->before))goto bad;
        if(r->pa==ZFH_CAM(0x15120) && !zfh_wait(h,r->pa,1u<<31,(r->before&1)?0u:1u<<31,1000))goto bad;
    }
    h->clocks_restored=true;h->opened=false;return ZFI_OK;
bad:h->poison=true;return ZFI_RESTORE;
}
