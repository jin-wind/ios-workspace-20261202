/* Built-in HakiosBattery real-gauge provider. No bus or polling ownership. */
#ifndef HAKIOS_BATTERY_PROVIDER_H
#define HAKIOS_BATTERY_PROVIDER_H
#include <stdint.h>
#ifndef HAKIOS_BATTERY_ZIYI_ONLY
#define HAKIOS_BATTERY_ZIYI_ONLY 1
#endif
#define HAKIOS_BATTERY_SAMPLE_VERSION 1u
#define HAKIOS_BATTERY_SOC (1u << 0)
#define HAKIOS_BATTERY_MV (1u << 1)
#define HAKIOS_BATTERY_MA (1u << 2)
#define HAKIOS_BATTERY_TEMP (1u << 3)
#define HAKIOS_BATTERY_ALL 15u
#define HAKIOS_BATTERY_FRESH_MS 15000u
struct hakios_battery_sample {
    uint32_t size, version, valid_mask, reserved;
    uint64_t measured_ms; /* before first read; hakios_battery_now_ms() domain */
    int32_t soc_percent, voltage_mv;
    int32_t current_ma; /* signed: positive INTO battery; never charging state */
    int32_t temperature_millic; /* exact, NOT MiCode legacy deci-C */
};
enum hakios_battery_result {
    HAKIOS_BATTERY_OK = 0, HAKIOS_BATTERY_ARGUMENT = -1,
    HAKIOS_BATTERY_SESSION = -2, HAKIOS_BATTERY_STALE = -3,
    HAKIOS_BATTERY_UNAVAILABLE = -4, HAKIOS_BATTERY_ORDER = -5
};
#ifdef __cplusplus
extern "C" {
#endif
/* Sleepable thread context only, never IRQ/quiesce; internally serialized.
 * Parent must qualify ALL FOUR native reads before subscribing. Exclusive
 * producer lease: 0 = already subscribed/unavailable. No listener callback.
 * Unsubscribe revokes token and clears values synchronously. A late publish
 * with a revoked token cannot recreate them. Stop/join bus work separately.
 * The single built-in IOPMPowerSource remains attached with no battery facts.
 */
uint64_t hakios_battery_subscribe(void);
uint64_t hakios_battery_now_ms(void);
/* REPLACE, not merge: absent bits remove previous properties. Zero is real
 * only with its bit set. Invalid envelope/range/staleness clears whole sample.
 * Older/equal measurements are rejected without replacing a newer sample.
 * 100 MaxCapacity is a percentage denominator ONLY when real SOC is valid;
 * it is never a fallback SOC or a physical/design charge-capacity claim.
 */
int hakios_battery_publish_sample(uint64_t token,
                                 const struct hakios_battery_sample *sample);
int hakios_battery_invalidate(uint64_t token); /* any read/transport failure */
int hakios_battery_expire(uint64_t token); /* call each parent poll/timer tick */
int hakios_battery_unsubscribe(uint64_t token);
/* Coherent snapshot; zero valid_mask on unavailable/expired. Also expires
 * properties on read. Timer MUST call expire while no reader is running. */
int hakios_battery_get_sample(struct hakios_battery_sample *out);
int hakios_battery_is_ziyi(void);
/* Donor ABI bridge; default ziyi-only build rejects this unmasked input. */
void HakiosBatteryReport(const void *state, unsigned size);
#ifdef __cplusplus
}
#endif
/* Nearest, ties away from zero, int64 intermediate avoids INT_MIN overflow. */
static inline int32_t hakios_battery_round(int32_t value, int32_t divisor)
{
    int64_t v = value;
    return (int32_t)(v < 0 ? -((-v + divisor / 2) / divisor)
                           : (v + divisor / 2) / divisor);
}
#endif
