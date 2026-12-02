#include "gd2_controls.h"
#include <errno.h>
#include <stddef.h>

static int supported(enum gd2_model model)
{
    return model == GD2_MODEL_GD2_SOURCE_STUDY;
}

static uint32_t clamp(uint32_t value, uint32_t low, uint32_t high)
{
    return value < low ? low : value > high ? high : value;
}

int gd2_gain_encode(enum gd2_model model, uint32_t q10, struct gd2_gain *out)
{
    struct gd2_gain result = {0};
    uint32_t bounded;
    if (!supported(model)) return ENOTSUP;
    if (out == NULL) return EINVAL;
    bounded = clamp(q10, GD2_GAIN_UNITY_Q10, GD2_GAIN_MAX_Q10);
    /* Official GD2 gain2reg: gain * 32 / BASEGAIN, BASEGAIN=1024.
     * In Q10 this is floor(q10/32); division avoids multiply overflow. */
    result.code = (uint16_t)(bounded / 32u);
    result.actual_q10 = (uint32_t)result.code * 32u;
    if (bounded != q10) result.adjustments |= GD2_GAIN_CLAMPED;
    if (result.actual_q10 != bounded) result.adjustments |= GD2_GAIN_QUANTIZED;
    *out = result;
    return 0;
}

int gd2_gain_decode(enum gd2_model model, uint16_t code, uint32_t *out)
{
    if (!supported(model)) return ENOTSUP;
    if (out == NULL) return EINVAL;
    if (code < 32u || code > 512u) return ERANGE;
    /* Mathematical inverse of the public GD2 encoding, NOT a separately
     * recovered GD2SM03 regToRealGain implementation. */
    *out = (uint32_t)code * 32u;
    return 0;
}

int gd2_plan_exposure(enum gd2_model model, const struct gd2_request *request,
                      struct gd2_plan *out)
{
    struct gd2_plan p = {0};
    uint32_t cit, fll;
    int rc;
    if (!supported(model)) return ENOTSUP;
    if (request == NULL || out == NULL) return EINVAL;
    rc = gd2_gain_encode(model, request->analog_gain_q10, &p.analog);
    if (rc != 0) return rc;
    p.adjustments = p.analog.adjustments;
    cit = clamp(request->cit_lines, GD2_CIT_MIN, GD2_CIT_MAX);
    if (cit != request->cit_lines) p.adjustments |= GD2_CIT_CLAMPED;
    if (request->frame_lines == 0) {
        /* CIT was bounded first: no wrap even for UINT32_MAX input. */
        fll = cit + GD2_CIT_MARGIN;
        if (fll < GD2_FLL_MIN) fll = GD2_FLL_MIN;
    } else {
        fll = clamp(request->frame_lines, GD2_FLL_MIN, GD2_FLL_MAX);
        if (fll != request->frame_lines) p.adjustments |= GD2_FLL_CLAMPED;
        if (cit > fll - GD2_CIT_MARGIN) {
            cit = fll - GD2_CIT_MARGIN;
            p.adjustments |= GD2_CIT_FIT_FRAME;
        }
    }
    p.cit_lines = (uint16_t)cit;
    p.frame_lines = (uint16_t)fll;
    /* Pure proposed normal-mode transaction. Assumes stock init/res4 and the
     * correct direct register page; contains NO stream/page/shift/DGain writes.
     * Addresses and 16-bit data are transmitted MSB first. Hold is ONE byte.
     * An integrator must serialize the entire sequence and handle partial I/O,
     * release failure, poisoning, frame epochs and recovery outside this helper. */
    p.writes[0] = (struct gd2_write){0x0104, 1, 2, 1};
    p.writes[1] = (struct gd2_write){0x0340, p.frame_lines, 2, 2};
    p.writes[2] = (struct gd2_write){0x0202, p.cit_lines, 2, 2};
    p.writes[3] = (struct gd2_write){0x0204, p.analog.code, 2, 2};
    p.writes[4] = (struct gd2_write){0x0104, 0, 2, 1};
    *out = p;
    return 0;
}

int gd2_check_readback(enum gd2_model model, const struct gd2_plan *p,
                       const struct gd2_readback *r)
{
    uint32_t q10;
    if (!supported(model)) return ENOTSUP;
    if (p == NULL || r == NULL) return EINVAL;
    if (p->frame_lines < GD2_FLL_MIN || p->cit_lines < GD2_CIT_MIN ||
        p->cit_lines > (uint32_t)p->frame_lines - GD2_CIT_MARGIN ||
        gd2_gain_decode(model, p->analog.code, &q10) != 0 ||
        q10 != p->analog.actual_q10) return EINVAL;
    if (r->io_error != 0 || (r->valid_mask & GD2_READ_ALL) != GD2_READ_ALL)
        return EIO;
    if (r->cit_shift != 0 || r->fll_shift != 0) return ENOTSUP;
    if (r->group_hold != 0 || r->cit_lines != p->cit_lines ||
        r->frame_lines != p->frame_lines || r->analog_code != p->analog.code)
        return EIO;
    return 0;
}
