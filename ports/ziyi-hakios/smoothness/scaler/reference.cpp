#include "model.h"
namespace scalar {
struct IOMobileFramebuffer : FrameState {
	void drawRows(const RowJob *, int32_t, int32_t, uint32_t *);
};
#include "scalar_rows.inc"
}
void reference_draw(FrameState & state, const RowJob & job, int32_t y0, int32_t y1, uint32_t * scratch, unsigned)
{
	scalar::IOMobileFramebuffer fb;
	static_cast<FrameState &>(fb) = state;
	fb.drawRows(&job, y0, y1, scratch);
	state = fb;
}
uint32_t reference_blend(uint32_t a, uint32_t b, uint32_t w) { return scalar::blend(a, b, w); }
int64_t reference_sample_at(int64_t i, int64_t in, int64_t out) { return scalar::sample_at(i, in, out); }
