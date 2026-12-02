/* Static libmini PID1: explicit real BQ START, bounded observation, then STOP.
 * ZBL values are actual IORegistry OSNumbers, not a second gauge implementation.
 * No GUI, charging/presence inference, synthetic sample or partition operation.
 */
#include "mini.h"
#include "native_probe.h"

#define BQ_ALL 15u
#define BQ_PROPERTIES 0x7fu
#define BQ_FRESH_MS 15000u
#define COLLECT_US 30000000ull
#define POLL_US 5000000ull
#define REQUIRED_SAMPLES 3u
#define ENOENT_VALUE 2
#define EINTR_VALUE 4

_Static_assert(sizeof(int) == sizeof(int32_t), "public battery sysctls are int32");
_Static_assert(ZBL_NVALUES == 7u, "review the IORegistry value order on ABI change");

void bzero(void *p, size_t n)
{
    volatile uint8_t *q = p;
    while (n--) *q++ = 0;
}

struct elapsed_clock { uint64_t begin, last; };

static int now_us(uint64_t *out)
{
    struct timeval tv = {0};
    errno = 0;
    int rc = gettimeofday(&tv, NULL), error = errno;
    if (rc || tv.tv_sec < 0 || tv.tv_usec < 0 || tv.tv_usec >= 1000000 ||
        (uint64_t)tv.tv_sec > (UINT64_MAX - (unsigned)tv.tv_usec) / 1000000ull) {
        printf("BQ-LIFECYCLE FAIL clock rc=%d errno=%d\n", rc, error);
        return -1;
    }
    *out = (uint64_t)tv.tv_sec * 1000000ull + (unsigned)tv.tv_usec;
    return 0;
}

static int clock_begin(struct elapsed_clock *clock)
{
    if (now_us(&clock->begin)) return -1;
    clock->last = clock->begin;
    return 0;
}

static int elapsed_us(struct elapsed_clock *clock, uint64_t *elapsed)
{
    uint64_t now;
    if (now_us(&now)) return -1;
    if (now < clock->last) {
        printf("BQ-LIFECYCLE FAIL clock moved backwards\n");
        return -1;
    }
    clock->last = now;
    *elapsed = now - clock->begin;
    return 0;
}

/* select-based libmini usleep may be interrupted. Do not count an early wake
 * as a full poll/quiet interval; also bound retries if signals keep arriving.
 * These deadlines bound userspace observation, not a stuck kernel syscall.
 */
static int wait_until(struct elapsed_clock *clock, uint64_t target)
{
    for (unsigned retry = 0; retry < 64; ++retry) {
        uint64_t elapsed;
        if (elapsed_us(clock, &elapsed)) return -1;
        if (elapsed >= target) return 0;
        uint64_t delay = target - elapsed;
        if (delay > POLL_US) delay = POLL_US;
        errno = 0;
        int rc = usleep((unsigned)delay), error = errno;
        if (rc && error != EINTR_VALUE) {
            printf("BQ-LIFECYCLE FAIL sleep rc=%d errno=%d\n", rc, error);
            return -1;
        }
    }
    printf("BQ-LIFECYCLE FAIL sleep retry limit\n");
    return -1;
}

/* Writes are exactly one uint32_t operation, never the diagnostic output ABI.
 * An action failure still has a useful snapshot: callers inspect action_rc.
 */
static int probe(uint32_t action, struct zbl_probe *out, const char *phase)
{
    bzero(out, sizeof(*out));
    size_t bytes = sizeof(*out);
    errno = 0;
    int rc = sysctlbyname(ZBL_OID, out, &bytes,
        action ? &action : NULL, action ? sizeof(action) : 0);
    int error = errno;
    if (rc || bytes != sizeof(*out) || out->version != ZBL_VERSION ||
        out->size != sizeof(*out) || out->action != action ||
        out->reserved || out->monitor.reserved) {
        printf("BQ-LIFECYCLE FAIL %s wire rc=%d errno=%d bytes=%llu version=%u size=%u action=%u\n",
            phase, rc, error, (unsigned long long)bytes,
            out->version, out->size, out->action);
        return -1;
    }
    return 0;
}

/* Independent int64 arithmetic: nearest with ties away from zero, including
 * negative temperatures. Signed raw mA are copied, NEVER negated or abs(). */
static int32_t rounded(int32_t value, int32_t divisor)
{
    int64_t v = value;
    return (int32_t)((v + (v < 0 ? -(divisor / 2) : divisor / 2)) / divisor);
}

static const char *const property_names[ZBL_NVALUES] = {
    "CurrentCapacity", "MaxCapacity", "Voltage", "Amperage",
    "InstantAmperage", "Temperature", "HakiosTemperatureMilliC"
};

/* 1: qualified snapshot, 0: initial empty cache/in-flight snapshot, -1: fault. */
static int live_snapshot(const struct zbl_probe *p)
{
    if (p->action_rc || p->probe_error || p->monitor.running != 1 ||
        p->monitor.configured != 1 || p->monitor.stoppers || p->unknown_mask ||
        p->service_count > 1 || (p->property_mask & ~BQ_PROPERTIES) ||
        (p->valid_mask != 0 && p->valid_mask != BQ_ALL)) goto bad;
    if (p->valid_mask == BQ_ALL &&
        (p->sample[0] < 0 || p->sample[0] > 100 || p->sample[1] <= 0 ||
         p->sample[1] >= 65535 || p->sample[2] < -32768 || p->sample[2] > 32767 ||
         (int64_t)p->sample[3] + 273150 < 100 ||
         (int64_t)p->sample[3] + 273150 > 6553400 ||
         ((int64_t)p->sample[3] + 273150) % 100)) goto bad;
    if (!p->stable) {
        printf("BQ-LIFECYCLE WAIT changing snapshot measured_ms=%llu after_ms=%llu\n",
            (unsigned long long)p->measured_ms, (unsigned long long)p->after_ms);
        return 0;
    }
    if (p->stable != 1 || p->after_ms != p->measured_ms) goto bad;
    if (!p->valid_mask) {
        printf("BQ-LIFECYCLE WAIT no measurement service_count=%u props=0x%x\n",
            p->service_count, p->property_mask);
        return 0;
    }
    if (p->now_ms < p->measured_ms ||
        p->now_ms - p->measured_ms > BQ_FRESH_MS) goto bad;
    /* Provider stability alone does not finish registerService/updateStatus.
     * Missing/partial/old registry values earn no sample; the same bounded
     * collection slots retry them, never silently accepting propagation. */
    if (!p->service_count || p->property_mask != BQ_PROPERTIES) {
        printf("BQ-LIFECYCLE WAIT registry propagation services=%u props=0x%x measured_ms=%llu\n",
            p->service_count, p->property_mask, (unsigned long long)p->measured_ms);
        return 0;
    }
    if (!p->registry_id) goto bad;
    int32_t expected[ZBL_NVALUES] = {
        p->sample[0], 100, p->sample[1], p->sample[2], p->sample[2],
        rounded(p->sample[3], 10), p->sample[3]
    };
    for (unsigned i = 0; i < ZBL_NVALUES; ++i) {
        if (p->values[i] != expected[i]) {
            printf("BQ-LIFECYCLE WAIT IOKit propagation %s actual=%d expected=%d\n",
                property_names[i], p->values[i], expected[i]);
            return 0;
        }
    }
    return 1;
bad:
    printf("BQ-LIFECYCLE FAIL snapshot action_rc=%d probe_error=%u running=%u configured=%u stoppers=%u stable=%u valid=0x%x services=%u props=0x%x unknown=0x%x\n",
        p->action_rc, p->probe_error, p->monitor.running, p->monitor.configured,
        p->monitor.stoppers, p->stable, p->valid_mask, p->service_count,
        p->property_mask, p->unknown_mask);
    return -1;
}

enum { PUBLIC_MASK = 5, PUBLIC_KNOWN = 7, PUBLIC_COUNT = 15 };
static const char *const public_names[PUBLIC_COUNT] = {
    "kern.hakios.battery_soc", "kern.hakios.battery_voltage_mv",
    "kern.hakios.battery_current_ma", "kern.hakios.battery_temperature_c",
    "kern.hakios.battery_temperature_millic", "kern.hakios.battery_valid_mask",
    "kern.hakios.battery_soc_estimated", "kern.hakios.battery_present",
    "kern.hakios.battery_charger_present", "kern.hakios.battery_charging",
    "kern.hakios.battery_charger_action", "kern.hakios.battery_full_uah",
    "kern.hakios.battery_design_uah", "kern.hakios.battery_cycles",
    "kern.hakios.battery_from_dsp"
};
struct public_read { int rc, error, value; size_t bytes; };

static void read_public(struct public_read out[PUBLIC_COUNT])
{
    for (unsigned i = 0; i < PUBLIC_COUNT; ++i) {
        out[i].value = INT32_MIN;
        out[i].bytes = sizeof(out[i].value);
        errno = 0;
        out[i].rc = sysctlbyname(public_names[i], &out[i].value, &out[i].bytes, NULL, 0);
        out[i].error = errno;
    }
}

/* Unknown facts have no generation-dependent interpretation. Even a public
 * read bracket that crosses a new measurement must never expose these. */
static int unknown_absent(const struct public_read in[PUBLIC_COUNT])
{
    for (unsigned i = PUBLIC_KNOWN; i < PUBLIC_COUNT; ++i) {
        if (in[i].rc != -1 || in[i].error != ENOENT_VALUE) {
            printf("BQ-LIFECYCLE FAIL unknown %s rc=%d errno=%d actual=%d expected_ENOENT=2\n",
                public_names[i], in[i].rc, in[i].error, in[i].value);
            return 0;
        }
    }
    return 1;
}

/* NULL means stopped: valid_mask remains readable as 0; every value, including
 * soc_estimated, must be ENOENT. Unknown facts must be ENOENT even while live. */
static int check_public(const struct public_read in[PUBLIC_COUNT],
    const struct zbl_probe *p, const char *phase)
{
    int expected[PUBLIC_KNOWN] = {0};
    if (p) {
        expected[0] = p->sample[0]; expected[1] = p->sample[1];
        expected[2] = p->sample[2]; expected[3] = rounded(p->sample[3], 1000);
        expected[4] = p->sample[3]; expected[PUBLIC_MASK] = BQ_ALL;
    }
    int ok = 1;
    for (unsigned i = 0; i < PUBLIC_COUNT; ++i) {
        int present = (p && i < PUBLIC_KNOWN) || i == PUBLIC_MASK;
        int matches = present ? (!in[i].rc && in[i].bytes == sizeof(int) &&
            in[i].value == expected[i]) : (in[i].rc == -1 && in[i].error == ENOENT_VALUE);
        if (!matches) {
            printf("BQ-LIFECYCLE FAIL %s %s rc=%d errno=%d bytes=%llu actual=%d expect=%s%d\n",
                phase, public_names[i], in[i].rc, in[i].error,
                (unsigned long long)in[i].bytes, in[i].value,
                present ? "value:" : "ENOENT:", present ? expected[i] : ENOENT_VALUE);
            ok = 0;
        }
    }
    return ok;
}

static int same_sample(const struct zbl_probe *a, const struct zbl_probe *b)
{
    return a->measured_ms == b->measured_ms && a->valid_mask == b->valid_mask &&
        a->registry_id == b->registry_id &&
        !memcmp(a->sample, b->sample, sizeof(a->sample)) &&
        !memcmp(a->values, b->values, sizeof(a->values));
}

static int collect(struct elapsed_clock *clock, unsigned *distinct, uint64_t *registry)
{
    uint64_t previous = 0, elapsed = 0;
    /* One second for initial publication, then 5s observation intervals. Six
     * slots end at 26s, with the independent 30s check also covering call time.
     * Equal numeric readings are fine; only new measured_ms earns a sample. */
    for (unsigned slot = 0; slot < 6; ++slot) {
        struct zbl_probe before, after;
        struct public_read values[PUBLIC_COUNT];
        if (wait_until(clock, 1000000ull + slot * POLL_US) ||
            elapsed_us(clock, &elapsed)) return 0;
        if (elapsed >= COLLECT_US) break;
        if (probe(0, &before, "read-before")) return 0;
        int live = live_snapshot(&before);
        if (live < 0) return 0;
        if (!live) continue;
        if (*distinct && (before.measured_ms < previous || before.registry_id != *registry)) {
            printf("BQ-LIFECYCLE FAIL measurement order/service changed\n");
            return 0;
        }
        if (*distinct && before.measured_ms == previous) {
            printf("BQ-LIFECYCLE WAIT duplicate measured_ms=%llu\n", (unsigned long long)previous);
            continue;
        }
        read_public(values);
        if (!unknown_absent(values)) return 0;
        if (probe(0, &after, "read-after")) return 0;
        live = live_snapshot(&after);
        if (live < 0) return 0;
        if (!live || !same_sample(&before, &after)) {
            printf("BQ-LIFECYCLE WAIT public reads crossed a measurement; not counted\n");
            continue;
        }
        if (!check_public(values, &before, "live")) return 0;
        if (elapsed_us(clock, &elapsed)) return 0;
        if (elapsed >= COLLECT_US) break;
        previous = before.measured_ms;
        *registry = before.registry_id;
        ++*distinct;
        printf("BQ-LIFECYCLE SAMPLE distinct=%u measured_ms=%llu soc=%d mV=%d signed_mA=%d exact_mC=%d valid=0x%x services=%u props=0x%x unknown=0x%x\n",
            *distinct, (unsigned long long)previous, before.sample[0], before.sample[1],
            before.sample[2], before.sample[3], before.valid_mask, before.service_count,
            before.property_mask, before.unknown_mask);
        printf("BQ-LIFECYCLE API registry=%llu IOKit=%d/%d/%d/%d/%d/%d/%d public_exact=7 unknown_ENOENT=8 elapsed_ms=%llu\n",
            (unsigned long long)*registry, before.values[0], before.values[1], before.values[2],
            before.values[3], before.values[4], before.values[5], before.values[6],
            (unsigned long long)(elapsed / 1000));
        if (*distinct >= REQUIRED_SAMPLES) return 1;
    }
    printf("BQ-LIFECYCLE FAIL collection distinct=%u required=%u elapsed_ms=%llu budget_ms=30000\n",
        *distinct, REQUIRED_SAMPLES, (unsigned long long)(elapsed / 1000));
    return 0;
}

static int stopped(const struct zbl_probe *p, unsigned distinct, uint64_t registry,
    const char *phase)
{
    const struct zbl_monitor *m = &p->monitor;
    int joined = !m->running && !m->stoppers && m->details_valid == 1;
    int ok = !p->action_rc && !p->probe_error && p->stable == 1 && joined &&
        !p->valid_mask && !p->property_mask && !p->unknown_mask &&
        !p->measured_ms && !p->after_ms && p->service_count <= 1 &&
        (!p->service_count || p->registry_id) &&
        (!registry || (p->service_count == 1 && p->registry_id == registry)) &&
        !m->mapped && !m->ready && !m->poison && !m->shared_poison &&
        !m->nsave && !m->pins && !m->cfg_changed && !m->added_votes &&
        !m->terminal && !m->last_open && !m->last_read && !m->last_close &&
        !m->last_publish && !m->failures &&
        m->samples >= distinct && m->attempts >= m->samples;
    printf("BQ-LIFECYCLE %s %s action_rc=%d probe_error=%u joined=%d details=%u maps=%u ready=%u poison=%u/%u nsave=%u pins=%u cfg=%u votes=%u\n",
        phase, ok ? "OK" : "FAIL", p->action_rc, p->probe_error, joined, m->details_valid,
        m->mapped, m->ready, m->poison, m->shared_poison, m->nsave, m->pins,
        m->cfg_changed, m->added_votes);
    printf("BQ-LIFECYCLE %s terminal=%d last_open/read/close/publish=%d/%d/%d/%d attempts=%llu samples=%llu failures=%llu services=%u props=0x%x valid=0x%x unknown=0x%x\n",
        phase, m->terminal, m->last_open, m->last_read, m->last_close, m->last_publish,
        (unsigned long long)m->attempts, (unsigned long long)m->samples,
        (unsigned long long)m->failures, p->service_count, p->property_mask,
        p->valid_mask, p->unknown_mask);
    return ok;
}

int main(int argc, char **argv, char **envp)
{
    (void)argc; (void)argv; (void)envp;
    int fd = open("/dev/console", O_RDWR, 0);
    if (fd >= 0) { dup2(fd, 1); dup2(fd, 2); if (fd > 2) close(fd); }
    unsigned distinct = 0;
    uint64_t registry = 0, quiet_us = 0;
    int samples_ok = 0;
    struct elapsed_clock collection, quiet;
    struct zbl_probe start, stop, late;
    struct public_read public_values[PUBLIC_COUNT];
    printf("BQ-LIFECYCLE BEGIN explicit_START poll_ms=5000 budget_ms=30000 required_distinct=3\n");
    if (!clock_begin(&collection) && !probe(ZBL_START, &start, "START")) {
        printf("BQ-LIFECYCLE START action_rc=%d probe_error=%u configured=%u running=%u stoppers=%u\n",
            start.action_rc, start.probe_error, start.monitor.configured,
            start.monitor.running, start.monitor.stoppers);
        if (!start.action_rc && !start.probe_error && start.monitor.configured == 1 &&
            start.monitor.running == 1 && !start.monitor.stoppers)
            samples_ok = collect(&collection, &distinct, &registry);
    }

    /* Unconditional, even when START failed/partially succeeded or the ABI read
     * failed. Never reboot, return or restart the producer before this attempt. */
    int stop_wire = !probe(ZBL_STOP, &stop, "STOP");
    int stop_ok = stop_wire ? stopped(&stop, distinct, registry, "STOP") : 0;
    read_public(public_values);
    int stop_public = check_public(public_values, NULL, "stopped");
    int waited = !clock_begin(&quiet) && !wait_until(&quiet, 1000000ull) &&
        !elapsed_us(&quiet, &quiet_us) && quiet_us >= 1000000ull;
    int late_wire = !probe(0, &late, "post-stop-read");
    int late_ok = late_wire ? stopped(&late, distinct, registry, "POST-STOP") : 0;
    read_public(public_values);
    int late_public = check_public(public_values, NULL, "post-stop");
    int unchanged = stop_wire && late_wire &&
        stop.service_count == late.service_count && stop.registry_id == late.registry_id &&
        stop.monitor.configured == late.monitor.configured &&
        stop.monitor.attempts == late.monitor.attempts &&
        stop.monitor.samples == late.monitor.samples && stop.monitor.failures == late.monitor.failures;
    int no_late = waited && stop_ok && stop_public && late_ok && late_public && unchanged;
    printf("BQ-LIFECYCLE QUIET %s elapsed_ms=%llu counters_service_unchanged=%d public_mask0_values_ENOENT_checks=%d\n",
        no_late ? "OK" : "FAIL", (unsigned long long)(quiet_us / 1000),
        unchanged, stop_public && late_public);
    int result = samples_ok && distinct >= REQUIRED_SAMPLES && no_late ? 0 : 1;
    printf("BQ-LIFECYCLE EXIT %s distinct=%u no_UI_or_presence_or_charging_claim\n",
        result ? "FAIL" : "PASS", distinct);
    if (getpid() == 1) {
        if (no_late) {
            printf("BQ-LIFECYCLE HALT after_verified_STOP normal_RB_HALT=0x8\n");
            usleep(250000);
            errno = 0;
            int rc = reboot(0x08), error = errno; /* ordinary halt, no QUICK/NOSYNC */
            printf("BQ-LIFECYCLE HALT returned rc=%d errno=%d\n", rc, error);
        } else {
            printf("BQ-LIFECYCLE HOLD STOP/lifecycle proof incomplete; PID1 stays alive, no HALT/restart\n");
        }
        for (;;) usleep(1000000); /* Neither uncertain cleanup nor a failed halt may exit PID1. */
    }
    return result;
}
