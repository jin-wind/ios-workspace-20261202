/* Read-only BQ27Z561 standard-command client; no hardware access by itself. */
#ifndef ZIYI_BQ27Z561_H
#define ZIYI_BQ27Z561_H
#include <stddef.h>
#include <stdint.h>

#define ZFG_ADDR7 0x55u
#define ZFG_TIMEOUT_US 60000u
#define ZFG_POLL_MS 1000u
#define ZFG_FRESH_MS 15000u
enum zfg_field { ZFG_SOC, ZFG_VOLTAGE, ZFG_CURRENT, ZFG_TEMP, ZFG_FIELDS };
enum zfg_result {
    ZFG_OK = 0, ZFG_ARGUMENT = -1, ZFG_TRANSPORT = -2,
    ZFG_SHORT_READ = -3, ZFG_RANGE = -4, ZFG_NOT_QUALIFIED = -5,
    ZFG_STALE = -6, ZFG_RATE_LIMIT = -7, ZFG_CLOCK = -8
};
/* Exactly one pointer byte, repeated START, then two little-endian bytes.
 * Return received byte count (2), or a negative transport error. Never return
 * success for a short read; never change PEC mode, reset/power-cycle/recover the
 * bus or send other commands. Enforce timeout_us in the backend. Caller must
 * serialize with every other client of this shared I2C controller/pin pair. */
typedef int (*zfg_transfer_fn)(void *ctx, uint8_t addr7,
    const uint8_t *tx, size_t tx_len, uint8_t *rx, size_t rx_len,
    uint32_t timeout_us);
struct zfg_transport { void *ctx; zfg_transfer_fn transfer; };
struct zfg_client {
    struct zfg_transport transport;
    uint64_t last_attempt_ms;
    int attempted;
}; /* zero-initialize, then set transport; keep for the life of the bus */
struct zfg_sample {
    int valid;                 /* all four reads succeeded; never synthetic */
    int error, transport_error;
    enum zfg_field failed_field; /* ZFG_FIELDS if no field failed */
    uint64_t started_ms;       /* conservative freshness: before first read */
    uint16_t raw[ZFG_FIELDS];  /* unmodified little-endian register words */
    uint32_t soc_percent, voltage_mv;
    int32_t current_raw_ma;    /* signed word; + into battery, - discharge */
    int32_t current_micode_ma; /* MiCode fg_read_current: NEGATED raw sign */
    int32_t temperature_millic; /* exact Kelvin conversion: raw*100-273150 */
    int32_t temperature_micode_decic; /* MiCode legacy rounding: raw-2730 */
};
/* Only these four standard reads are representable. No write/register-dump API. */
int zfg_register(enum zfg_field field, uint8_t *reg);
int32_t zfg_signed_word(uint16_t word);
/* Low-level one-shot primitive (tests/initial diagnostic).
 * No cache, fallback SOC, clamp, charger state or charge-time estimate.
 * Always clears output, including after failed/partial sweeps. Synchronous;
 * all accesses externally serialized. Four values are not an atomic snapshot. */
int zfg_poll(const struct zfg_transport *, uint64_t started_ms,
             struct zfg_sample *out);
/* Production entry: at most one sweep/second, including retries after failure.
 * TI SLUUBO7 10.2.3 prohibits >2 full standard-command sweeps/second. */
int zfg_client_poll(struct zfg_client *, uint64_t started_ms,
                    struct zfg_sample *out);
int zfg_is_fresh(const struct zfg_sample *, uint64_t now_ms);
#endif
