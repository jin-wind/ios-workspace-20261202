/* Reuse the frozen 24 parser/transport/consumer scenarios without changing them.
 * Extra scenarios execute the candidate's actual initializer, boot-arg call and
 * ns conversion, including the absent-argument path (not just an assigned 0).
 */
#include <assert.h>
#include <stdint.h>
#include <string.h>
static int boot_present;
static uint32_t boot_value;
static unsigned boot_calls;
static int PE_parse_boot_argn(const char *name, void *p, int size) {
    assert(!strcmp(name, "ziyi_touch_hold_ms"));
    assert(size == sizeof(uint32_t));
    boot_calls++;
    if (!boot_present) return 0;
    memcpy(p, &boot_value, sizeof boot_value);
    return 1;
}
static void nanoseconds_to_absolutetime(uint64_t ns, uint64_t *ticks) { *ticks = ns; }
#define NSEC_PER_MSEC 1000000u
#define main existing_regression_main
#include "../host_test.c"
#undef main
#include "boot-config-extract.inc"

static void configured_begin(const char *name, int present, uint32_t value, uint32_t expected) {
    begin(name, 123); /* sentinel: the actual source initialization must replace it */
    boot_present = present; boot_value = value;
    unsigned before = boot_calls;
    struct tested_config c = candidate_configure();
    assert(boot_calls == before + 1 && c.ms == expected);
    assert(c.ticks == (uint64_t)expected * NSEC_PER_MSEC);
    hold_ms = c.ms; hold = c.ticks;
    printf("CONFIG present=%d supplied=%u effective_ms=%u\n", present, value, hold_ms);
}

int main(void) {
    assert(existing_regression_main() == 0);
    unsigned prior = cases;
    configured_begin("absent-arg-default-retains-until-real-UP", 0, 999, 0);
    report(100, one, sizeof one); idle(610); idle(5100); check(1, 1);
    assert(seen.bad == 0); report(5200, zero, sizeof zero); check(0, 2);

    configured_begin("explicit-zero-retains", 1, 0, 0);
    report(100, one, sizeof one); idle(5100); check(1, 1);
    report(5200, zero, sizeof zero); check(0, 2);

    configured_begin("explicit-500-restores-legacy-timeout", 1, 500, 500);
    report(100, two, sizeof two); idle(600); check(3, 2);
    idle(610); check(0, 4); assert(seen.bad == 0);
    report(700, two, sizeof two); check(3, 6);
    report(800, zero, sizeof zero); check(0, 8);

    configured_begin("other-nonzero-25-is-still-configurable", 1, 25, 25);
    report(100, one, sizeof one); idle(125); check(1, 1); idle(126); check(0, 2);

    configured_begin("absent-arg-two-finger-real-partial-UP", 0, 500, 0);
    report(100, two, sizeof two); idle(5100); check(3, 2);
    report(5200, second, sizeof second); check(2, 3);
    idle(8000); check(2, 3); report(8100, zero, sizeof zero); check(0, 4);

    configured_begin("absent-arg-preserves-ten-error-release", 0, 500, 0);
    report(100, two, sizeof two);
    for (unsigned i=1; i<=9; i++) frame(100+i, REPORT_TOUCH, one, sizeof one, 1);
    idle(5100); check(3, 2); /* neither malformed nor silence fabricates a release */
    frame(5110, REPORT_TOUCH, one, sizeof one, 1); check(0, 4); assert(errors == 10);

    configured_begin("absent-arg-preserves-restart-release", 0, 500, 0);
    report(100, two, sizeof two); idle(5100); check(3, 2);
    const uint8_t id[] = {0, MODE_APPLICATION};
    frame(5200, REPORT_IDENTIFY, id, sizeof id, 0); check(0, 4); assert(!stop);

    printf("DEFAULT_HOST_PASS extra=%u total=%u; no native input or game-freeze claim\n", cases-prior, cases);
    assert(cases-prior == 7 && cases == 31);
    return 0;
}
