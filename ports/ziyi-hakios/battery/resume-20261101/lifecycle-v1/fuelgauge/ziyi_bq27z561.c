#include "ziyi_bq27z561.h"

int zfg_register(enum zfg_field f, uint8_t *reg)
{
    if (!reg) return ZFG_ARGUMENT;
    switch (f) {
    case ZFG_SOC:     *reg = 0x2c; break;
    case ZFG_VOLTAGE: *reg = 0x08; break;
    case ZFG_CURRENT: *reg = 0x0c; break;
    case ZFG_TEMP:    *reg = 0x06; break;
    default: return ZFG_ARGUMENT;
    }
    return ZFG_OK;
}

int32_t zfg_signed_word(uint16_t w)
{
    /* Avoid implementation-defined unsigned -> signed narrowing. */
    return (w & 0x8000u) ? (int32_t)w - 65536 : (int32_t)w;
}

int zfg_poll(const struct zfg_transport *t, uint64_t now,
             struct zfg_sample *out)
{
    struct zfg_sample s = {0};
    if (!out) return ZFG_ARGUMENT;
    s.started_ms = now;
    s.failed_field = ZFG_FIELDS;
    *out = s;
    if (!t || !t->transfer) return out->error = ZFG_ARGUMENT;
    for (unsigned i = 0; i < ZFG_FIELDS; ++i) {
        uint8_t reg = 0, rx[2] = {0};
        (void)zfg_register((enum zfg_field)i, &reg);
        int rc = t->transfer(t->ctx, ZFG_ADDR7, &reg, 1, rx, 2, ZFG_TIMEOUT_US);
        if (rc != 2) {
            out->failed_field = (enum zfg_field)i;
            out->transport_error = rc;
            return out->error = rc < 0 ? ZFG_TRANSPORT : ZFG_SHORT_READ;
        }
        s.raw[i] = (uint16_t)((uint16_t)rx[0] | ((uint16_t)rx[1] << 8));
        /* Structural sanity only, not battery/thermal policy. 0% and -1mA
         * are legitimate; do NOT reject 0xffff for the signed current. */
        if ((i == ZFG_SOC && s.raw[i] > 100) ||
            ((i == ZFG_VOLTAGE || i == ZFG_TEMP) &&
             (s.raw[i] == 0 || s.raw[i] == 0xffffu))) {
            out->failed_field = (enum zfg_field)i;
            return out->error = ZFG_RANGE;
        }
    }
    s.soc_percent = s.raw[ZFG_SOC];
    s.voltage_mv = s.raw[ZFG_VOLTAGE];
    s.current_raw_ma = zfg_signed_word(s.raw[ZFG_CURRENT]);
    s.current_micode_ma = -s.current_raw_ma;
    s.temperature_millic = (int32_t)s.raw[ZFG_TEMP] * 100 - 273150;
    s.temperature_micode_decic = (int32_t)s.raw[ZFG_TEMP] - 2730;
    s.valid = 1;
    *out = s;
    return ZFG_OK;
}

int zfg_is_fresh(const struct zfg_sample *s, uint64_t now)
{
    if (!s || !s->valid || s->error) return ZFG_STALE;
    if (now < s->started_ms || now - s->started_ms > ZFG_FRESH_MS)
        return ZFG_STALE;
    return ZFG_OK;
}

int zfg_client_poll(struct zfg_client *c, uint64_t now, struct zfg_sample *out)
{
    if (!out) return ZFG_ARGUMENT;
    *out = (struct zfg_sample){0};
    out->failed_field = ZFG_FIELDS;
    out->started_ms = now;
    if (!c) return out->error = ZFG_ARGUMENT;
    if (c->attempted) {
        if (now < c->last_attempt_ms) return out->error = ZFG_CLOCK;
        if (now - c->last_attempt_ms < ZFG_POLL_MS)
            return out->error = ZFG_RATE_LIMIT;
    }
    c->attempted = 1;
    c->last_attempt_ms = now;
    return zfg_poll(&c->transport, now, out);
}
