/* HOST candidate. 70/71 are DT-proven pair; their order is an inference.
 * Not interchangeable with the independently qualified PMIC SDA8/SCL9.
 * A single explicit trial may test this inference; NEVER auto-swap/retry. */
#ifndef ZIYI_FRONT_BB_PROFILE_H
#define ZIYI_FRONT_BB_PROFILE_H
#include "front_hw.h"
#define ZFB_SDA 70u
#define ZFB_SCL 71u
#define ZFB_PIN_ORDER_TRIAL 7071u
#define ZFB_PIN_ORDER_PROVEN 0u
#define ZFB_READ_CAP_US 40000u
/* Rear transfer: 58 bounded SCL-high calls at <=500us each, plus fixed
 * 5us edges. No retry loops.40ms is a return-time check, not preemption. */
typedef int (*zfb_read_once_fn)(struct zfh *,uint8_t rx[2],size_t *received);
#endif
