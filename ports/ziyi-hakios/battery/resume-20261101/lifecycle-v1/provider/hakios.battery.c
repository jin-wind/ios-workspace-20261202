/* Donor ABI entry points and sysctl names, backed by the real-gauge provider.
 * No UEFI battery_shared_pa mapper and no hidden polling thread. */
#ifdef HAKIOS_BATTERY_HOST_TEST
#include "test_bsd_mock.h"
#else
#include <kern/clock.h>
#include <mach/mach_time.h>
#include <libkern/libkern.h>
#include <pexpert/pexpert.h>
#include <sys/hakios.input.h>
#include <sys/sysctl.h>
#include <sys/systm.h>
#include <sys/errno.h>
#endif
#include "hakios.battery.provider.h"

uint64_t hakios_battery_now_ms(void)
{
    uint64_t ticks = mach_continuous_time(), ns;
    absolutetime_to_nanoseconds(ticks, &ns);
    return ns / 1000000;
}
int hakios_battery_is_ziyi(void)
{
#if HAKIOS_BATTERY_ZIYI_ONLY
    return 1;
#else
    uint32_t ziyi = 0;
    return PE_parse_boot_argn("ziyi", &ziyi, sizeof(ziyi)) && ziyi == 1;
#endif
}
void hakios_battery_init(void)
{
    /* ziyi's parent owns qualification, mapping, polling and teardown. Even
     * battery=1 battery_shared_pa=... can NEVER select an old UEFI fallback. */
    printf("battery: real sample provider; waiting for qualified producer\n");
}
void hakios_battery_report(const struct hakios_battery_state *b)
{
    HakiosBatteryReport(b, b ? sizeof(*b) : 0);
}
int hakios_battery_temperature(void)
{
    struct hakios_battery_sample s;
    if (hakios_battery_get_sample(&s) || !(s.valid_mask & HAKIOS_BATTERY_TEMP))
        return -273; /* existing thermal-guard ABI sentinel, not a published value */
    return hakios_battery_round(s.temperature_millic, 1000);
}

enum battery_sysctl_field { B_SOC, B_MV, B_MA, B_C, B_MC, B_MASK, B_UNKNOWN,
    B_NO_ESTIMATE, B_FROM_DSP };
static int battery_sysctl SYSCTL_HANDLER_ARGS
{
    struct hakios_battery_sample s;
    int value;
    (void)oidp; (void)arg1;
    (void)hakios_battery_get_sample(&s);
    switch (arg2) {
    case B_SOC:
        if (!(s.valid_mask & HAKIOS_BATTERY_SOC)) return ENOENT;
        value = s.soc_percent; break;
    case B_MV:
        if (!(s.valid_mask & HAKIOS_BATTERY_MV)) return ENOENT;
        value = s.voltage_mv; break;
    case B_MA:
        if (!(s.valid_mask & HAKIOS_BATTERY_MA)) return ENOENT;
        value = s.current_ma; break;
    case B_C:
        if (!(s.valid_mask & HAKIOS_BATTERY_TEMP)) return ENOENT;
        value = hakios_battery_round(s.temperature_millic, 1000); break;
    case B_MC:
        if (!(s.valid_mask & HAKIOS_BATTERY_TEMP)) return ENOENT;
        value = s.temperature_millic; break;
    case B_MASK: value = (int)s.valid_mask; break;
    case B_NO_ESTIMATE:
        if (!(s.valid_mask & HAKIOS_BATTERY_SOC)) return ENOENT;
        value = 0; break; /* real SOC, not estimated */
    /* No source claim on donor/ziyi snapshots without a source-type field. */
    default: return ENOENT;
    }
    return SYSCTL_OUT(req, &value, sizeof(value));
}
SYSCTL_NODE(_kern, OID_AUTO, hakios, CTLFLAG_RW | CTLFLAG_LOCKED, 0, "HakiOS phone bits");
#define BATTERY_SYSCTL(name, field, desc) \
    SYSCTL_PROC(_kern_hakios, OID_AUTO, name, CTLTYPE_INT | CTLFLAG_RD | CTLFLAG_LOCKED, \
        NULL, field, battery_sysctl, "I", desc)
BATTERY_SYSCTL(battery_soc, B_SOC, "real SOC percent; ENOENT when unknown");
BATTERY_SYSCTL(battery_voltage_mv, B_MV, "real millivolts; ENOENT when unknown");
BATTERY_SYSCTL(battery_current_ma, B_MA, "signed mA, positive into battery; ENOENT when unknown");
BATTERY_SYSCTL(battery_temperature_c, B_C, "rounded Celsius; ENOENT when unknown");
BATTERY_SYSCTL(battery_temperature_millic, B_MC, "exact milli-Celsius; ENOENT when unknown");
BATTERY_SYSCTL(battery_valid_mask, B_MASK, "valid field bits; zero means no measurements");
BATTERY_SYSCTL(battery_present, B_UNKNOWN, "not measured by four-register client");
BATTERY_SYSCTL(battery_charger_present, B_UNKNOWN, "not measured by four-register client");
BATTERY_SYSCTL(battery_charging, B_UNKNOWN, "not inferred from SOC/current");
BATTERY_SYSCTL(battery_soc_estimated, B_NO_ESTIMATE, "0 only with a real SOC measurement");
BATTERY_SYSCTL(battery_charger_action, B_UNKNOWN, "no charger action available");
BATTERY_SYSCTL(battery_full_uah, B_UNKNOWN, "no full charge measurement available");
BATTERY_SYSCTL(battery_design_uah, B_UNKNOWN, "no design charge available");
BATTERY_SYSCTL(battery_cycles, B_UNKNOWN, "no cycle measurement available");
BATTERY_SYSCTL(battery_from_dsp, B_FROM_DSP, "source not represented in partial sample ABI");
