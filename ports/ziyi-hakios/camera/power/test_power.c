/* Finite host-only fixtures: no device tools, MMIO maps, or real power. */
#include "ziyi_camera_power.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define DB 0x80860000ULL
#define RSC 0x17a20000ULL
#define CORE 0x0c400000ULL
#define OWNER 0x0c42d000ULL
#define OBS 0x0c440000ULL
#define CH 0x0c500000ULL
#define SLOT 0xfa0u
static struct fixture {
    uint32_t db[0x20000/4], rsc[0x10000/4], core[0x3000/4], owner[0x4000/4];
    uint8_t gpio[256];
    uint32_t obs_status, obs_data, write_status, write_data;
    unsigned apid, rpmh_writes, gpio_writes, observer_reads, requests, progress;
    bool locked[2], no_reply, stale_completion, fail_gpio, rt_unavailable;
    uint32_t addr[16], data[16];
} f;

static bool read32(void *cookie,uint64_t pa,uint32_t *v)
{
    (void)cookie;assert(!(pa&3));
    if (pa>=DB && pa<DB+sizeof(f.db)) {*v=f.db[(pa-DB)/4];return true;}
    if (pa>=RSC && pa<RSC+sizeof(f.rsc)) {
        uint32_t off=(uint32_t)(pa-RSC);
        if (off==SLOT+0x3c && f.progress && !f.no_reply && !f.stale_completion) {
            if (++f.progress>=3) {
                f.rsc[(SLOT+0x3c)/4]=0x10101;f.rsc[(SLOT+0x18)/4]=1;f.rsc[0xd04/4]=2;f.progress=0;
            }
        }
        *v=f.rsc[off/4];return true;
    }
    if (pa>=CORE && pa<CORE+sizeof(f.core)) {*v=f.core[(pa-CORE)/4];return true;}
    if (pa>=OWNER && pa<OWNER+sizeof(f.owner)) {*v=f.owner[(pa-OWNER)/4];return true;}
    if (pa==OBS+0x20*f.apid+8) {*v=f.obs_status;return true;}
    if (pa==OBS+0x20*f.apid+0x18) {*v=f.obs_data;return true;}
    if (pa==CH+0x1000*f.apid+8) {*v=f.write_status;return true;}
    assert(!"unexpected physical read");return false;
}
static bool write32(void *cookie,uint64_t pa,uint32_t v)
{
    (void)cookie;assert(!(pa&3));
    if (pa>=RSC && pa<RSC+sizeof(f.rsc)) {
        uint32_t off=(uint32_t)(pa-RSC);assert(f.locked[ZCP_RPMH]);f.rpmh_writes++;
        assert(off==SLOT+0x14 || off==SLOT+0x1c || off==SLOT+0x30 || off==SLOT+0x34 || off==SLOT+0x38 || off==0xd08);
        if (off==0xd08) {assert(v==2);f.rsc[0xd04/4]&=~v;return true;}
        f.rsc[off/4]=v;
        if (off==SLOT+0x14 && v==0x1010000) {
            unsigned n=f.requests++;assert(n<16);
            f.addr[n]=f.rsc[(SLOT+0x34)/4];f.data[n]=f.rsc[(SLOT+0x38)/4];
            assert(f.addr[n]==0x4ad00 || f.addr[n]==0x4ad04 || f.addr[n]==0x4ad08);
            f.progress=1;
            if (!f.stale_completion) {f.rsc[(SLOT+0x3c)/4]=0;f.rsc[(SLOT+0x18)/4]=0;}
        }
        return true;
    }
    if (pa==OBS+0x20*f.apid) {
        assert(f.locked[ZCP_SPMI]);assert((v&~0xff0u)==0x8000000u);
        f.observer_reads++;f.obs_status=1;f.obs_data=f.gpio[(v>>4)&255];return true;
    }
    if (pa==CH+0x1000*f.apid+0x10) {assert(f.locked[ZCP_SPMI]);f.write_data=v;return true;}
    if (pa==CH+0x1000*f.apid) {
        unsigned reg=(v>>4)&255;assert(f.locked[ZCP_SPMI] && (v&~0xff0u)==0);
        assert(reg==0x41 || reg==0x42 || reg==0x40 || reg==0x44 || reg==0x46);
        f.gpio_writes++;
        if (f.fail_gpio) {f.write_status=3;return true;}
        f.gpio[reg]=(uint8_t)f.write_data;f.write_status=1;
        if (!f.rt_unavailable)
            f.gpio[0x10]=(f.gpio[0x41]&7)==0 && (f.gpio[0x40]&3)==1 && f.gpio[0x44]==0x80 && (f.gpio[0x46]&0x80);
        return true;
    }
    assert(!"unexpected physical write");return false;
}
static void delay_us(void *c,uint32_t us) {(void)c;(void)us;}
static void log_event(void *c,const char *s,uint64_t a,uint64_t b)
{(void)c;(void)s;(void)a;(void)b;assert(!f.locked[ZCP_SPMI]);}
static bool acquire(void *c,enum zcp_bus bus) {(void)c;assert(!f.locked[bus]);f.locked[bus]=true;return true;}
static void release(void *c,enum zcp_bus bus) {(void)c;assert(f.locked[bus]);f.locked[bus]=false;}
static struct zcp_power setup(void)
{
    struct zcp_power p;struct zcp_ops ops={0,read32,write32,delay_us,log_event,acquire,release};
    memset(&f,0,sizeof(f));f.apid=0x13;
    f.db[0]=1;f.db[1]=0x0c0330db;f.db[2]=4;f.db[3]=(1u<<16)|24;f.db[4]=0x100;
    f.db[36]=0x636f646c;f.db[37]=0x36;f.db[40]=0x4ad00;f.db[41]=4;f.db[42]=0x12301;
    f.rsc[4/4]=0x04010100;f.rsc[12/4]=0x800c8104;f.rsc[0xd00/4]=1;
    for (unsigned i=0;i<8;i++) f.rsc[(0xd00+0x2a0*i+0x18)/4]=1;
    f.core[0]=0x70000000;f.core[1]=0x80000300;f.core[(0x2000+4*f.apid)/4]=0x28a00;
    /* Actual owner's id-v1 reported config: VIN1, mode1, out0, pull5, en80, RT0. */
    f.gpio[4]=0x10;f.gpio[5]=0x10;f.gpio[0x40]=1;f.gpio[0x41]=1;f.gpio[0x42]=5;f.gpio[0x46]=0x80;
    assert(zcp_init(&p,&ops)==ZCP_OK);return p;
}
int main(void)
{
    struct zcp_power p;struct zcp_reset_report r;unsigned cases=0;
    p=setup();assert(zcp_discover_vaf(&p)==ZCP_OK && p.ldoc6_address==0x4ad00 && p.ldoc6_aux==0x12301);
    assert(!f.rpmh_writes);cases++;
    p=setup();assert(zcp_vaf_on(&p,0,ZCP_REQUIRE_RESTORABLE)==ZCP_PRIOR_VOTE_UNKNOWN && !f.rpmh_writes);cases++;
    p=setup();assert(zcp_vaf_on(&p,0,ZCP_EXPLICIT_KEEP_UNKNOWN_VOTE)==ZCP_OK);
    assert(f.requests==3 && p.slot_restored && f.data[0]==2800 && f.data[1]==7 && f.data[2]==1);
    assert(zcp_vaf_finish(&p)==ZCP_VOTE_LEFT_APPLIED && f.requests==3 && !p.actual_prior_vote_restored);cases++;
    p=setup();struct zcp_vaf_prior prior={true,2800,4,0};
    assert(zcp_vaf_on(&p,&prior,ZCP_REQUIRE_RESTORABLE)==ZCP_OK && zcp_vaf_finish(&p)==ZCP_OK);
    assert(f.requests==6 && f.data[3]==0 && f.data[4]==2800 && f.data[5]==4 && p.actual_prior_vote_restored);cases++;
    p=setup();f.rsc[(SLOT+0x34)/4]=0x1234;
    assert(zcp_vaf_on(&p,0,ZCP_EXPLICIT_KEEP_UNKNOWN_VOTE)==ZCP_BUSY && !f.rpmh_writes);cases++;
    p=setup();f.db[37]=0x37;assert(zcp_discover_vaf(&p)==ZCP_NOT_FOUND && !f.rpmh_writes);cases++;
    p=setup();f.no_reply=true;assert(zcp_vaf_on(&p,0,ZCP_EXPLICIT_KEEP_UNKNOWN_VOTE)==ZCP_TIMEOUT);
    assert(p.poisoned && !p.slot_restored && zcp_vaf_finish(&p)==ZCP_POISONED);cases++;
    p=setup();f.stale_completion=true;f.rsc[(SLOT+0x3c)/4]=0x10101;
    assert(zcp_vaf_on(&p,0,ZCP_EXPLICIT_KEEP_UNKNOWN_VOTE)==ZCP_TIMEOUT && p.poisoned);cases++;
    p=setup();assert(zcp_pm8008_reset_read(&p,&r)==ZCP_OK && r.valid_mask==255 && r.apid==0x13);
    assert(!r.expected_active_config && !r.sampled_high && !f.gpio_writes);cases++;
    p=setup();assert(zcp_pm8008_reset_ensure_high(&p,&r)==ZCP_OK && r.sampled_high && r.expected_active_config);
    assert(f.gpio_writes==2 && p.reset.before[0]==1 && p.reset.before[3]==0);
    assert(zcp_pm8008_reset_restore(&p,&r)==ZCP_OK && p.reset.restored && f.gpio_writes==4);
    assert(r.vin==1 && r.mode==1 && r.out_source==0 && r.pull==5 && r.enable==0x80 && !r.sampled_high);cases++;
    p=setup();f.gpio[0x41]=0;f.gpio[0x44]=0x80;f.gpio[0x10]=1;
    assert(zcp_pm8008_reset_ensure_high(&p,&r)==ZCP_OK && !f.gpio_writes);
    assert(zcp_pm8008_reset_restore(&p,&r)==ZCP_OK && !f.gpio_writes);cases++;
    p=setup();f.gpio[5]=0x11;
    assert(zcp_pm8008_reset_ensure_high(&p,&r)==ZCP_PROFILE && !f.gpio_writes);cases++;
    p=setup();f.owner[f.apid]=1;
    assert(zcp_pm8008_reset_read(&p,&r)==ZCP_OK);
    assert(zcp_pm8008_reset_ensure_high(&p,&r)==ZCP_PROFILE && !f.gpio_writes);cases++;
    p=setup();assert(zcp_pm8008_reset_ensure_high(&p,&r)==ZCP_OK);f.owner[f.apid]=1;
    assert(zcp_pm8008_reset_restore(&p,&r)==ZCP_STALE && f.gpio_writes==2);cases++;
    p=setup();f.fail_gpio=true;
    assert(zcp_pm8008_reset_ensure_high(&p,&r)==ZCP_IO && p.reset.poisoned);
    assert(zcp_pm8008_reset_restore(&p,&r)==ZCP_POISONED && f.gpio_writes==1);cases++;
    p=setup();f.rt_unavailable=true;
    assert(zcp_pm8008_reset_ensure_high(&p,&r)==ZCP_OK && r.expected_active_config && !r.sampled_high);
    assert(zcp_pm8008_reset_restore(&p,&r)==ZCP_OK && r.vin==1 && r.out_source==0);cases++;
    p=setup();f.rt_unavailable=true;f.gpio[0x10]=1; /* stale RT1 in output-only mode */
    assert(zcp_pm8008_reset_ensure_high(&p,&r)==ZCP_OK && r.expected_active_config);
    assert(zcp_pm8008_reset_restore(&p,&r)==ZCP_OK && r.vin==1 && r.out_source==0);cases++;
    assert(!f.locked[0] && !f.locked[1]);
    printf("PASS %u bounded host cases; no native device access\n",cases);
    return 0;
}
