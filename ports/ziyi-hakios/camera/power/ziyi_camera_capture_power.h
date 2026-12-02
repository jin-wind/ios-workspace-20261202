#ifndef ZIYI_CAMERA_CAPTURE_POWER_H
#define ZIYI_CAMERA_CAPTURE_POWER_H
#include "ziyi_camera_power.h"

/* Independent, single-probe RX-power sidecar. Original VAF/reset APIs and
 * files are unchanged. Uses the SAME ops and hakios_rsc_lock reservation.
 *
 * Fixed allowlist/profile (NOT a general address/value voter):
 * mmcx.lvl logical64, mx.lvl logical64, mxc.lvl logical192;
 * ldob6 1200mV/mode7/enable1; ldoc10 880mV/mode7/enable1.
 * ARC writes are indices found by EXACT match in each resource's live aux
 * table. Logical64/192, DT phandles and VDD enum values are never indices.
 * All five resources are resolved and cross-checked before the first vote.
 *
 * Targets: PLL0 Lucid EVO1200MHz, CPHY RX266666667Hz, PHY timer300MHz,
 * IFE-lite/CSID400MHz (also slow AHB80MHz). Main owns clocks/GDSC/PHY.
 * This does not enable CSI/DMA/IRQs, touch SPMI/I2C, or register a camera.
 * No voltage feedback or fresh hardware functionality is implied by ACK.
 *
 * No prior voter history is available through this compact API. REQUIRE
 * returns ZCP_PRIOR_VOTE_UNKNOWN without writes. Explicit KEEP is mandatory.
 * finish leaves actual votes applied and returns ZCP_VOTE_LEFT_APPLIED;
 * only borrowed TCS programming state is restored, never an invented off.
 * Main should stop/restore its clocks before finish. Use once per boot;
 * state is a single static sidecar bound to this p, not a framework/cache.
 * Any uncertain transport failure poisons p so VAF cannot reuse that TCS.
 */
int zcp_capture_on(struct zcp_power *p, enum zcp_vaf_policy policy);
int zcp_capture_finish(struct zcp_power *p);
#endif
