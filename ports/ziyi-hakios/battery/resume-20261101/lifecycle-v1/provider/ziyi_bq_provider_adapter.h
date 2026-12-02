#ifndef ZIYI_BQ_PROVIDER_ADAPTER_H
#define ZIYI_BQ_PROVIDER_ADAPTER_H
#include "hakios.battery.provider.h"
#include "ziyi_bq27z561.h"
/* Call only after native four-read qualification and with the active lease.
 * The client clears failed sweeps: never reinterpret failed_field as a partial
 * success. The generic provider permits partial samples from future clients. */
static inline int hakios_battery_publish_bq(uint64_t token,
                                           const struct zfg_sample *bq)
{
    struct hakios_battery_sample s = {sizeof(s), HAKIOS_BATTERY_SAMPLE_VERSION,
        HAKIOS_BATTERY_ALL, 0, 0, 0, 0, 0, 0};
    if (!bq || !bq->valid || bq->error)
        return hakios_battery_invalidate(token);
    s.size = sizeof(s);
    s.version = HAKIOS_BATTERY_SAMPLE_VERSION;
    s.valid_mask = HAKIOS_BATTERY_ALL;
    s.measured_ms = bq->started_ms;
    s.soc_percent = (int32_t)bq->soc_percent;
    s.voltage_mv = (int32_t)bq->voltage_mv;
    s.current_ma = bq->current_raw_ma; /* NOT current_micode_ma */
    s.temperature_millic = bq->temperature_millic;
    return hakios_battery_publish_sample(token, &s);
}
#endif
