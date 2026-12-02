#ifndef ZIYI_FRONT_POWER_H
#define ZIYI_FRONT_POWER_H
#include "ziyi_camera_power.h"
/* Native-proven rear TCS transport, owned/namespaced copy with ONLY five targets:
 * mmcx64/GDSC+CCI, mxc192/PLL0 1200MHz; directXO MCLK, no PLL2/mx vote;
 * smpb8 1128mV(main only), bobc1 3008mV, smpb1 1800mV.
 * ARC indices come from matching live command-db aux values, NEVER literals.
 * Parent VRM votes change voltage and enable ONLY, not mode/headroom registers.
 * REQUIRE_RESTORABLE => no writes: no caller voter history exists.
 * KEEP_UNKNOWN must be an explicit MAIN choice, and is reported, not restored.
 * Caller serializes RSC users; no sleep/IRQ-disabled shutdown execution. */
int zfp_survey(struct zcp_power *, bool auxiliary);
int zfp_on(struct zcp_power *, enum zcp_vaf_policy, bool auxiliary);
int zfp_finish(struct zcp_power *);
#endif
