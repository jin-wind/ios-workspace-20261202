#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include "row_job.inc"

// Only the state touched by the unchanged drawRows method; no fake kernel API.
struct FrameState {
	uint8_t * fBase;
	uint32_t fPanelHeight, fRowBytes;
	uint32_t * fColumn;
	uint16_t * fColumnWeight;
	bool fDiff;
	uint64_t fDiffPixels;
	uint32_t fDiffLeft, fDiffRight, fDiffTop, fDiffBottom;
};
using Draw = void (*)(FrameState &, const RowJob &, int32_t, int32_t, uint32_t *, unsigned);
void reference_draw(FrameState &, const RowJob &, int32_t, int32_t, uint32_t *, unsigned);
void candidate_draw(FrameState &, const RowJob &, int32_t, int32_t, uint32_t *, unsigned);
uint32_t reference_blend(uint32_t, uint32_t, uint32_t);
int64_t reference_sample_at(int64_t, int64_t, int64_t);
void candidate_vertical(const uint32_t *, const uint32_t *, uint32_t *, uint32_t, uint32_t, uint32_t);
void candidate_horizontal(const uint32_t *, const uint32_t *, const uint16_t *, uint32_t *, uint32_t, uint32_t);
