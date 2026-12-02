#include "ziyi_battery_poll.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned checks;
#define C(x) do{checks++;assert(x);}while(0)
enum { AT_SUB=1,AT_MAP,AT_CLAIM,AT_OPEN,AT_READ,AT_CLOSE,AT_RELEASE,AT_PUBLISH };
struct model {
    int stopped,stop_at,revoke_at,map_fail,claim_fail,open_fail,read_fail,close_fail,poison;
    unsigned mapped,unmapped,claimed,released,opened,read,closed,published,invalidated,unsubscribed,shared_bad;
    int held;uint64_t now,lease,seq,last;int have;
    struct hakios_battery_sample value;
} m;
static void trigger(int at)
{
    if(m.stop_at==at)m.stopped=1;
    if(m.revoke_at==at)m.lease=0;
}
uint64_t hakios_battery_subscribe(void)
{if(m.lease)return 0;m.lease=++m.seq;trigger(AT_SUB);return m.lease;}
int hakios_battery_publish_sample(uint64_t token,const struct hakios_battery_sample *v)
{
    trigger(AT_PUBLISH);
    if(!token||token!=m.lease)return HAKIOS_BATTERY_SESSION;
    C(!m.held);C(v->valid_mask==15);C(v->version==1);
    if(m.now<v->measured_ms || m.now-v->measured_ms>15000)return HAKIOS_BATTERY_STALE;
    m.value=*v;m.published++;m.have=1;m.last=v->measured_ms;return 0;
}
int hakios_battery_invalidate(uint64_t token)
{if(!token||token!=m.lease)return HAKIOS_BATTERY_SESSION;m.value.valid_mask=0;m.invalidated++;return 0;}
int hakios_battery_expire(uint64_t token)
{
    if(!token||token!=m.lease)return HAKIOS_BATTERY_SESSION;
    if(m.value.valid_mask && (m.now<m.value.measured_ms||m.now-m.value.measured_ms>15000)){
        m.value.valid_mask=0;return HAKIOS_BATTERY_STALE;
    }
    return 0;
}
int hakios_battery_unsubscribe(uint64_t token)
{if(!token||token!=m.lease)return HAKIOS_BATTERY_SESSION;m.lease=0;m.value.valid_mask=0;m.unsubscribed++;return 0;}
static int stopping(void *p){(void)p;return m.stopped;}
static int map(void *p){(void)p;trigger(AT_MAP);if(m.map_fail)return -1;m.mapped++;return 0;}
static void unmap(void *p){(void)p;C(!m.held);m.unmapped++;C(m.unmapped<=m.mapped);}
static int claim(void *p){(void)p;trigger(AT_CLAIM);if(m.claim_fail)return -1;C(!m.held);m.held=1;m.claimed++;return 0;}
static void release(void *p){(void)p;C(m.held);m.held=0;m.released++;trigger(AT_RELEASE);}
static int open_bus(void *p){(void)p;C(m.held);m.opened++;trigger(AT_OPEN);return m.open_fail;}
static int read_bus(void *p,struct zfg_sample *s)
{
    (void)p;C(m.held);m.read++;trigger(AT_READ);
    *s=(struct zfg_sample){.valid=!m.read_fail,.error=m.read_fail,.started_ms=m.now,
        .soc_percent=0,.voltage_mv=4021,.current_raw_ma=0,.temperature_millic=-50};
    return m.read_fail;
}
static int close_bus(void *p){(void)p;C(m.held);m.closed++;trigger(AT_CLOSE);return m.close_fail;}
static int poisoned(void *p){(void)p;return m.poison;}
static void shared_bad(void *p){(void)p;C(m.held);m.shared_bad++;}
static const struct zbp_ops ops={NULL,stopping,map,unmap,claim,release,open_bus,read_bus,close_bus,poisoned,shared_bad};
static struct zbp_session fresh(void)
{
    struct zbp_session s={0};memset(&m,0,sizeof(m));C(zbp_start(&s,&ops,0)==0);return s;
}
int main(void)
{
    struct zbp_session s=fresh();C(!m.mapped);C(zbp_tick(&s,0)==0);
    C(m.published==1&&m.value.soc_percent==0&&m.value.current_ma==0&&m.value.temperature_millic==-50);
    C(m.mapped==1&&!m.unmapped&&m.closed==1&&!m.held);
    for(uint64_t t=1;t<5000;t+=17){m.now=t;C(zbp_tick(&s,t)==ZBP_IDLE);}
    m.now=5000;C(zbp_tick(&s,5000)==ZBP_SAMPLE);C(m.mapped==1&&m.read==2&&m.closed==2);
    m.stopped=1;C(zbp_tick(&s,5001)==ZBP_STOP&&m.value.valid_mask==0);
    zbp_finish(&s);C(m.unmapped==1&&m.unsubscribed==1);zbp_finish(&s);C(m.unmapped==1);
    C(zbp_tick(&s,10000)==ZBP_STOP);
    for(int at=AT_MAP;at<=AT_RELEASE;at++){
        s=fresh();m.stop_at=at;C(zbp_tick(&s,0)==ZBP_STOP);C(!m.published);
        C(!m.held);if(m.opened)C(m.closed==m.opened);
        zbp_finish(&s);C(m.unmapped==m.mapped&&m.claimed==m.released);
    }
    s=(struct zbp_session){0};memset(&m,0,sizeof(m));m.stop_at=AT_SUB;C(zbp_start(&s,&ops,0)==ZBP_STOP);C(!m.lease&&!m.mapped&&m.unsubscribed==1);
    s=fresh();m.map_fail=1;C(zbp_tick(&s,0)==ZBP_IO);C(!m.opened&&!m.mapped);zbp_finish(&s);C(!m.unmapped);
    s=fresh();m.claim_fail=1;C(zbp_tick(&s,0)==ZBP_POISON);C(!m.opened&&!m.held);zbp_finish(&s);C(m.unmapped==1);
    for(unsigned fault=0;fault<3;fault++){
        s=fresh();if(fault==0)m.open_fail=-3;if(fault==1)m.read_fail=-4;if(fault==2)m.close_fail=-5;
        C(zbp_tick(&s,0)==(fault==2?ZBP_POISON:ZBP_IO));C(!m.published&&m.closed==1&&!m.value.valid_mask);
        C(!m.held);m.stopped=1;zbp_finish(&s);C(m.unmapped==1);
    }
    s=fresh();m.poison=1;C(zbp_tick(&s,0)==ZBP_POISON);C(m.shared_bad==1&&!m.published);
    m.now=5000;C(zbp_tick(&s,5000)==ZBP_POISON&&m.opened==1);zbp_finish(&s);C(m.unmapped==1);
    C(zbp_start(&s,&ops,5000)==ZBP_POISON);
    s=fresh();m.revoke_at=AT_PUBLISH;C(zbp_tick(&s,0)==ZBP_LEASE&&m.published==0);zbp_finish(&s);C(m.unmapped==1);
    s=fresh();C(hakios_battery_unsubscribe(s.token)==0);C(zbp_tick(&s,0)==ZBP_LEASE&&!m.mapped);zbp_finish(&s);
    s=fresh();m.now=1;C(zbp_tick(&s,1)==0);C(zbp_tick(&s,0)==ZBP_CLOCK);C(!m.value.valid_mask);zbp_finish(&s);
    s=fresh();uint64_t old=s.token;C(zbp_start(&s,&ops,0)==ZBP_IO&&s.token==old);
    C(zbp_tick(&s,0)==0);zbp_finish(&s);m.now=5000;C(zbp_start(&s,&ops,5000)==0&&s.token!=old);
    C(zbp_tick(&s,5000)==0);zbp_finish(&s);C(m.mapped==2&&m.unmapped==2);
    for(unsigned rounds=1;rounds<=100;rounds++){
        s=fresh();for(unsigned i=0;i<rounds;i++){m.now=(uint64_t)i*5000;C(zbp_tick(&s,m.now)==0);}
        zbp_finish(&s);C(m.mapped==1&&m.unmapped==1&&m.opened==rounds&&m.closed==rounds&&!m.held&&!m.lease);
    }
    printf("PASS %u polling lifecycle checks; host callbacks, no hardware\n",checks);
}
