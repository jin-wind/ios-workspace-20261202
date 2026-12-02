/* HOST-only GD2 normal-exposure planner. No I/O, driver hook or native claim.
 * See HANDOFF.txt for source provenance and the GD2 -> GD2SM03 qualification gap.
 */
#ifndef GD2_CONTROLS_H
#define GD2_CONTROLS_H
#include <stdint.h>

/* Zero-initialized/default callers MUST remain unsupported. This explicit model
 * selects a source-derived HOST hypothesis, not permission to enable a backend. */
enum gd2_model {
    GD2_MODEL_UNKNOWN = 0,
    GD2_MODEL_GD2_SOURCE_STUDY = 1
};

#define GD2_NATIVE_VERIFIED 0
#define GD2_GAIN_UNITY_Q10 1024u
#define GD2_GAIN_MAX_Q10 16384u
#define GD2_CIT_MIN 6u
#define GD2_CIT_MAX 65515u
#define GD2_FLL_MIN 1654u
#define GD2_FLL_MAX 65535u
#define GD2_CIT_MARGIN 20u
/* Stock CamX declaration, NOT a measured release/SOF-to-visible-frame offset. */
#define GD2_DECLARED_DELAY_FRAMES 2u
#define GD2_WRITE_COUNT 5u

enum gd2_adjustment {
    GD2_GAIN_CLAMPED = 1u << 0,
    GD2_GAIN_QUANTIZED = 1u << 1,
    GD2_CIT_CLAMPED = 1u << 2,
    GD2_FLL_CLAMPED = 1u << 3,
    GD2_CIT_FIT_FRAME = 1u << 4
};

struct gd2_gain {
    uint16_t code;          /* 0x0204, 32..512; never a Sony reciprocal code */
    uint32_t actual_q10;    /* analog only; NOT sensor/ISP total gain */
    uint32_t adjustments;
};

struct gd2_request {
    uint32_t cit_lines;
    uint32_t analog_gain_q10;
    /* 0: auto-extend FLL to fit CIT. Nonzero: fixed FLL, clip CIT to fit.
     * Both policies explicitly report all clipping in adjustments. */
    uint32_t frame_lines;
};

struct gd2_write {
    uint16_t address;
    uint16_t value;
    uint8_t address_bytes;
    uint8_t data_bytes;
};

struct gd2_plan {
    uint16_t cit_lines;
    uint16_t frame_lines;
    struct gd2_gain analog;
    uint32_t adjustments;
    struct gd2_write writes[GD2_WRITE_COUNT];
};

enum gd2_read_mask {
    GD2_READ_CIT = 1u << 0,
    GD2_READ_FLL = 1u << 1,
    GD2_READ_AGAIN = 1u << 2,
    GD2_READ_HOLD = 1u << 3,
    GD2_READ_CIT_SHIFT = 1u << 4,
    GD2_READ_FLL_SHIFT = 1u << 5,
    GD2_READ_ALL = (1u << 6) - 1u
};

struct gd2_readback {
    /* Caller must supply fresh reads for THIS completed transaction. A matching
     * historical sample or an ACK alone is insufficient; this pure helper cannot
     * establish freshness, sensor identity or frame association. */
    uint32_t valid_mask;
    int io_error;           /* Any write/release/read error: do not accept. */
    uint16_t cit_lines;     /* read16 0x0202 */
    uint16_t frame_lines;   /* read16 0x0340 */
    uint16_t analog_code;   /* read16 0x0204 */
    uint16_t cit_shift;     /* read16 0x0704, normal mode must be 0 */
    uint16_t fll_shift;     /* read16 0x0702, normal mode must be 0 */
    uint8_t group_hold;     /* read8 0x0104, released must be 0 */
};

/* Returns 0 or a positive errno. Outputs are unchanged on any error.
 * UNKNOWN/unsupported models return ENOTSUP; callers opt in ONLY for HOST study.
 * The planner saturates requests before narrowing; the decoder NEVER saturates
 * an invalid readback (0, <32 or >512 stays an error, not plausible metadata). */
int gd2_gain_encode(enum gd2_model, uint32_t q10, struct gd2_gain *);
int gd2_gain_decode(enum gd2_model, uint16_t code, uint32_t *q10);
int gd2_plan_exposure(enum gd2_model, const struct gd2_request *, struct gd2_plan *);

/* 0 means REGISTER CONSISTENCY ONLY. Not hardware success, effective-frame
 * metadata, digital-gain validation, AE convergence or optical correctness.
 * Nonzero shifts are ENOTSUP. Missing/failed reads or mismatches are EIO. */
int gd2_check_readback(enum gd2_model, const struct gd2_plan *,
                       const struct gd2_readback *);
#endif
