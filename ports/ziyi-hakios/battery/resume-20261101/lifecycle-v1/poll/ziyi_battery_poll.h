/* Host-testable worker lifecycle. Single worker owns this object; request_stop
 * is an external atomic predicate, not mutation of the worker's state. */
#ifndef ZIYI_BATTERY_POLL_H
#define ZIYI_BATTERY_POLL_H
#include <stdint.h>
#include <stddef.h>
#include "../fuelgauge/ziyi_bq27z561.h"
#include "../provider/hakios.battery.provider.h"
#define ZBP_PERIOD_MS 5000u
enum zbp_result { ZBP_SAMPLE=0,ZBP_IDLE=1,ZBP_STOP=2,ZBP_IO=-1,
    ZBP_POISON=-2,ZBP_LEASE=-3,ZBP_CLOCK=-4 };
struct zbp_ops {
    void *cookie;
    int (*stopping)(void *);
    int (*map)(void *); /* cleans any partial maps itself on failure */
    void (*unmap)(void *); /* worker only, after all callbacks finished */
    int (*claim)(void *);
    void (*release)(void *);
    int (*open)(void *);
    int (*read)(void *,struct zfg_sample *);
    int (*close)(void *);
    int (*poisoned)(void *);
    void (*mark_shared_poison)(void *); /* while claim is held */
};
struct zbp_session {
    struct zbp_ops ops;
    uint64_t token,next_ms,last_ms,attempts,samples,failures;
    int mapped,started,terminal,last_open,last_read,last_close,last_publish;
};
/* Zero initialize before first start. A clean finish permits a new lease;
 * double start or poison never does. No map/MMIO in start. */
int zbp_start(struct zbp_session *,const struct zbp_ops *,uint64_t now_ms);
int zbp_tick(struct zbp_session *,uint64_t now_ms);
/* Stop request must already be visible. Runs ONLY after callbacks return.
 * Unsubscribe is idempotent from this object's perspective; external owner may
 * revoke token earlier so a late sample cannot repopulate provider properties. */
void zbp_finish(struct zbp_session *);
#endif
