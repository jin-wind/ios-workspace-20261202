#include "ziyi_battery_poll.h"
static void invalid(struct zbp_session *s)
{ if(s->token)(void)hakios_battery_invalidate(s->token); }
static int stop(struct zbp_session *s)
{ return s->ops.stopping(s->ops.cookie); }
int zbp_start(struct zbp_session *s,const struct zbp_ops *o,uint64_t now)
{
    if(!s||!o||!o->stopping||!o->map||!o->unmap||!o->claim||!o->release||
       !o->open||!o->read||!o->close||!o->poisoned||!o->mark_shared_poison||
       now>UINT64_MAX-ZBP_PERIOD_MS)return ZBP_IO;
    if(s->started||s->mapped||s->token)return ZBP_IO;
    if(s->terminal==ZBP_POISON)return ZBP_POISON;
    *s=(struct zbp_session){0};s->ops=*o;s->last_ms=now;s->next_ms=now;
    if(stop(s))return ZBP_STOP;
    s->token=hakios_battery_subscribe();
    if(!s->token)return ZBP_LEASE;
    if(stop(s)){
        (void)hakios_battery_unsubscribe(s->token);s->token=0;return ZBP_STOP;
    }
    s->started=1;return 0;
}
int zbp_tick(struct zbp_session *s,uint64_t now)
{
    if(!s||!s->started)return ZBP_STOP;
    if(s->terminal)return s->terminal;
    if(stop(s)){invalid(s);return ZBP_STOP;}
    if(now<s->last_ms||now>UINT64_MAX-ZBP_PERIOD_MS){invalid(s);return s->terminal=ZBP_CLOCK;}
    s->last_ms=now;
    if(hakios_battery_expire(s->token)==HAKIOS_BATTERY_SESSION)return s->terminal=ZBP_LEASE;
    if(now<s->next_ms)return ZBP_IDLE;
    s->next_ms=now+ZBP_PERIOD_MS;s->attempts++;
    if(!s->mapped){
        if(s->ops.map(s->ops.cookie)){s->failures++;invalid(s);return s->terminal=ZBP_IO;}
        s->mapped=1;
    }
    if(stop(s)){invalid(s);return ZBP_STOP;}
    if(s->ops.claim(s->ops.cookie)){s->failures++;invalid(s);return s->terminal=ZBP_POISON;}
    if(stop(s)){s->ops.release(s->ops.cookie);invalid(s);return ZBP_STOP;}
    struct zfg_sample reading={0};
    s->last_open=s->ops.open(s->ops.cookie);s->last_read=ZFG_NOT_QUALIFIED;
    if(!s->last_open&&!stop(s))s->last_read=s->ops.read(s->ops.cookie,&reading);
    /* Always restore after an attempted open, including partial qualification. */
    s->last_close=s->ops.close(s->ops.cookie);
    int poisoned=s->ops.poisoned(s->ops.cookie)||s->last_close!=0;
    if(poisoned)s->ops.mark_shared_poison(s->ops.cookie);
    s->ops.release(s->ops.cookie);
    if(poisoned){s->failures++;invalid(s);return s->terminal=ZBP_POISON;}
    if(stop(s)){invalid(s);return ZBP_STOP;}
    if(s->last_open||s->last_read||s->last_close||!reading.valid||reading.error||
       reading.soc_percent>100||reading.voltage_mv>INT32_MAX){
        s->failures++;invalid(s);return ZBP_IO;
    }
    struct hakios_battery_sample sample={
        .size=sizeof(sample),.version=HAKIOS_BATTERY_SAMPLE_VERSION,
        .valid_mask=HAKIOS_BATTERY_ALL,.measured_ms=reading.started_ms,
        .soc_percent=(int32_t)reading.soc_percent,.voltage_mv=(int32_t)reading.voltage_mv,
        .current_ma=reading.current_raw_ma,.temperature_millic=reading.temperature_millic
    };
    /* Provider checks lease generation atomically. An external unsubscribe
     * racing this call makes it reject rather than resurrect values. */
    s->last_publish=hakios_battery_publish_sample(s->token,&sample);
    if(s->last_publish){
        s->failures++;invalid(s);
        if(s->last_publish==HAKIOS_BATTERY_SESSION)return s->terminal=ZBP_LEASE;
        return ZBP_IO;
    }
    s->samples++;return ZBP_SAMPLE;
}
void zbp_finish(struct zbp_session *s)
{
    if(!s||!s->started)return;
    if(s->token)(void)hakios_battery_unsubscribe(s->token);
    s->token=0;s->started=0;
    if(s->mapped){s->ops.unmap(s->ops.cookie);s->mapped=0;}
}
