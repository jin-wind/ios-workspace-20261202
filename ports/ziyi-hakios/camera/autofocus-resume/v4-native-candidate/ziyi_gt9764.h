/* ziyi Sunny IMX766 GT9764 preparation, local stock evidence in parameters.json.
 * No MMIO, power ownership, allocation, EEPROM writing, or autofocus algorithm.
 * The caller serializes the ENTIRE operation with the existing sensor bus.
 * Position means last ACKed DAC command, NOT Hall readback or optical focus.
 */
#ifndef ZIYI_GT9764_H
#define ZIYI_GT9764_H
#include <stdbool.h>
#include <stdint.h>
#include <sys/errno.h>

#define ZAF_ADDRESS7 0x0cu
#define ZAF_NO_FOCUS UINT32_MAX
#define ZAF_PROOF_IDENTITY 1u
#define ZAF_PROOF_AF_CHECKSUM 2u
#define ZAF_FACTORY_PROOFS 3u
#define ZAF_REVIEW_FACTORY_INTERVAL 1u
#define ZAF_REVIEW_STOCK_INIT_PARK 2u
#define ZAF_REVIEW_TEST_PARAMETERS 4u
#define ZAF_REQUIRED_TEST_REVIEWS 7u
#define ZAF_STOCK_INIT_FIRST 430u
#define ZAF_STOCK_INIT_LAST 370u
#define ZAF_STOCK_PARK 512u
#define ZAF_STOCK_PARK_STEP 50u
#define ZAF_STOCK_PARK_DELAY_US 10000u
#define ZAF_TEST_MAX_SESSIONS 2u /* v4 two-session diagnostic, NOT an endless reopen loop */

struct zaf_profile {
    uint32_t proofs, min_code, max_code, infinity_code, macro_code;
    uint32_t coarse_step, fine_step, dwell_us;
    uint32_t test_reviews, max_moves;
};
struct zaf_io {
    void *ctx;
    bool (*write)(void *, uint8_t slave7, const uint8_t *, unsigned);
    void (*wait_us)(void *, uint32_t);
};
struct zaf_state {
    struct zaf_profile profile;
    struct zaf_io io;
    uint32_t position, moves, sessions; /* boot totals, NEVER reset by open/close */
    bool active, faulted, started, parked;
    /* parked is a consumed-on-open last-ACK512 receipt, not a pose readback.
     * The adapter revokes it on stream/DMA/VIO teardown failure. */
};

static inline bool zaf_inside(const struct zaf_profile *p, uint32_t n)
{ return n >= p->min_code && n <= p->max_code; }

static inline bool zaf_profile_ok(const struct zaf_profile *p)
{
    /* Diagnostic-only fork: factory facts + EXPLICIT TEST REVIEW,
     * not v1's asserted travel/init proof mask. Pin this phone's interval;
     * arbitrary/expanded profiles and old synthetic proof=15 are rejected. */
    return p && p->proofs == ZAF_FACTORY_PROOFS &&
        p->test_reviews == ZAF_REQUIRED_TEST_REVIEWS &&
        p->min_code == 331u && p->max_code == 735u &&
        p->infinity_code == 331u && p->macro_code == 735u &&
        zaf_inside(p, ZAF_STOCK_INIT_FIRST) && zaf_inside(p, ZAF_STOCK_INIT_LAST) &&
        zaf_inside(p, ZAF_STOCK_PARK) &&
        p->coarse_step > 0 && p->coarse_step <= 16u &&
        p->fine_step > 0 && p->fine_step <= p->coarse_step &&
        p->dwell_us >= ZAF_STOCK_PARK_DELAY_US && p->dwell_us <= 100000u &&
        p->max_moves > 0 && p->max_moves <= 96u;
}

static inline int zaf_fault(struct zaf_state *s)
{
    s->faulted=true; s->active=false; s->parked=false; s->position=ZAF_NO_FOCUS;
    return EIO; /* sticky for this boot, no retry/re-zero/recovery park */
}

static inline int zaf_write(struct zaf_state *s, uint8_t reg, uint16_t data,
                          unsigned width, uint32_t delay)
{
    uint8_t b[3] = {reg, (uint8_t)data, 0};
    /* Only the three exact stock control values, and the calibrated DAC. */
    if (!s || s->faulted || !s->io.write || !s->io.wait_us) return EIO;
    if (width == 2 && reg == 3 && zaf_inside(&s->profile, data)) {
        b[1] = (uint8_t)(data >> 8); b[2] = (uint8_t)data;
    } else if (!(width == 1 && ((reg == 2 && data == 2) ||
                               (reg == 6 && data == 0x40) ||
                               (reg == 7 && data == 5)))) return EINVAL;
    if (!s->io.write(s->io.ctx, ZAF_ADDRESS7, b, width + 1)) {
        return zaf_fault(s); /* partial I2C write has unknown effect */
    }
    if (delay) s->io.wait_us(s->io.ctx, delay);
    if (reg == 3) s->position = data;
    return 0;
}

static inline int zaf_open(struct zaf_state *s, bool requested, bool rails_ready,
                         const struct zaf_profile *p, const struct zaf_io *io)
{
    if (!s) return EINVAL;
    if (s->faulted) return EIO; /* latch for the boot; do not reset unknown pose */
    if (s->active) return EBUSY;
    if (!s->started) s->position=ZAF_NO_FOCUS;
    if (!requested || !rails_ready || !zaf_profile_ok(p)) return ENOTSUP;
    if (s->started && !s->parked) return zaf_fault(s); /* no clean-close receipt */
    if (s->sessions >= ZAF_TEST_MAX_SESSIONS) return ENOSPC; /* no VCM I/O */
    if (!io || !io->write || !io->wait_us) return EINVAL;
    /* Consume receipt BEFORE any I/O. Power cycling is not assumed to retain
     * DAC512 physically: each authorized session uses the exact stock init.
     * Failed init can never reuse the receipt; moves is not reset/refunded. */
    s->parked=false; s->position=ZAF_NO_FOCUS; s->sessions++;
    s->profile = *p; s->io = *io; s->started = true;
    /* Exact linked stock regSetting, NOT DW9800's reset/zero parking recipe.
     * The two initial moves are stock exceptions to the later small-step cap;
     * ZAF_REVIEW_STOCK_INIT_PARK records source review, NOT native proof. */
    int e;
    if ((e=zaf_write(s,2,2,1,1000)) || (e=zaf_write(s,6,0x40,1,100)) ||
        (e=zaf_write(s,7,5,1,100)) ||
        (e=zaf_write(s,3,ZAF_STOCK_INIT_FIRST,2,20000)) ||
        (e=zaf_write(s,3,ZAF_STOCK_INIT_LAST,2,0))) return e;
    s->io.wait_us(s->io.ctx, p->dwell_us);
    s->active = true;
    return 0;
}

static inline int zaf_set_focus(struct zaf_state *s, uint32_t code)
{
    if (!s) return EINVAL;
    if (s->faulted) return EIO;
    if (!s->active) return ENOTSUP;
    if (!zaf_inside(&s->profile,s->position)) return zaf_fault(s);
    if (!zaf_inside(&s->profile, code)) return ERANGE; /* reject, never clamp */
    uint32_t delta = code > s->position ? code - s->position : s->position - code;
    if (delta > s->profile.coarse_step) return ERANGE; /* HakiOS walks the target */
    if (!delta) return 0;
    if (s->moves >= s->profile.max_moves) return ENOSPC; /* no budget reset */
    int e=zaf_write(s,3,(uint16_t)code,2,s->profile.dwell_us);
    if (!e) s->moves++;
    return e;
}

static inline int zaf_close(struct zaf_state *s)
{
    if (!s) return EINVAL;
    if (s->faulted) return EIO; /* do not guess a starting pose after a NACK */
    if (!s->active) return s->started && !s->parked ? zaf_fault(s) : 0;
    if (!zaf_inside(&s->profile,s->position)) return zaf_fault(s);
    /* Stock GetParkLens: towards 512 by <=50, 10ms per step. NOT toward zero.
     * No unproven power-down register write; the existing camera owns rails. */
    for (unsigned i=0; s->position != ZAF_STOCK_PARK && i<5; i++) {
        uint32_t at=s->position, to=ZAF_STOCK_PARK;
        if (at < to && to-at > ZAF_STOCK_PARK_STEP) to=at+ZAF_STOCK_PARK_STEP;
        if (at > to && at-to > ZAF_STOCK_PARK_STEP) to=at-ZAF_STOCK_PARK_STEP;
        int e=zaf_write(s,3,(uint16_t)to,2,ZAF_STOCK_PARK_DELAY_US);
        if (e) return zaf_fault(s);
    }
    if (s->position != ZAF_STOCK_PARK) {
        return zaf_fault(s);
    }
    s->parked=true; s->active=false; s->position=ZAF_NO_FOCUS;
    return 0;
}
#endif
