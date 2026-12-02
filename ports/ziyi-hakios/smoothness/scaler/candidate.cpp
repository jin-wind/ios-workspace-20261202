#include "model.h"
namespace candidate {
// Host harness only. The real patch uses a boot-time TUNABLE, never thread-local.
static thread_local uint32_t gScalerNeon;
struct IOMobileFramebuffer : FrameState {
	void drawRows(const RowJob *, int32_t, int32_t, uint32_t *);
};
#include "candidate_rows.inc"
static_assert(ZIYI_SCALER_NEON_AVAILABLE == 1, "tests must execute real AArch64 NEON");
}
void candidate_draw(FrameState & state, const RowJob & job, int32_t y0, int32_t y1, uint32_t * scratch, unsigned mode)
{
	candidate::gScalerNeon = mode;
	candidate::IOMobileFramebuffer fb;
	static_cast<FrameState &>(fb) = state;
	fb.drawRows(&job, y0, y1, scratch);
	state = fb;
}
void candidate_vertical(const uint32_t * a, const uint32_t * b, uint32_t * out, uint32_t first, uint32_t last, uint32_t w)
{
	uint32_t c = candidate::ziyi_scaler_vertical_prefix(a, b, out, first, last, w);
	for (; c <= last; c++) {
		out[c] = a[c] == b[c] ? a[c] : candidate::blend(a[c], b[c], w);
	}
}
void candidate_horizontal(const uint32_t * from, const uint32_t * columns, const uint16_t * weights, uint32_t * out, uint32_t n, uint32_t sw)
{
	candidate::ziyi_scaler_horizontal_neon(from, columns, weights, out, n, sw);
}
