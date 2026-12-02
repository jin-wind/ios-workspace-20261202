#ifndef HAKIOS_ZIYI_BATTERY_POLL_H
#define HAKIOS_ZIYI_BATTERY_POLL_H
/* Built-in optional producer. Normal init/stop are sleepable, never IRQ context.
 * Stop revokes publication BEFORE waiting; a timeout NEVER frees active maps.
 * Quiesce is memory-only and does not call provider/MMIO/logging/locks. */
void hakios_ziyi_battery_monitor_init(void);
int hakios_ziyi_battery_monitor_resume(void); /* explicit clean wake only; new lease/maps */
int hakios_ziyi_battery_monitor_stop(void);
void hakios_ziyi_battery_monitor_quiesce(void);
/* Actual shared mutex for QUP1/GCC vote RMW, not an ownership boolean.
 * EVERY other writer sharing vote0x62008 must honor it; see amp-guard.patch.
 * Mark poison while holding claim, release afterwards. No recovery/reset API. */
int zbp_qup_claim(void);
void zbp_qup_poison(void);
void zbp_qup_release(void);
#endif
