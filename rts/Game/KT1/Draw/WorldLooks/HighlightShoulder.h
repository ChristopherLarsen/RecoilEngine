/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 highlight shoulder (playtest bugs 25 and 28, 2027-01-01). The maps' sun and sky give a flat roof about 1.7 times its
// paint and a face turned to the sun about 2.7 times, and the picture is drawn without a display curve, so paint brighter than
// 0.58 was clipped: sand-coloured Hadean roofs turned white. Lit colour up to KNEE is unchanged; above it the brightest
// channel eases towards 1, reached at WHITE, and the other two keep their ratio to it, so the hue stays.
// Before the emissive light, which may still pass 1. ModelFragProgGL4.glsl kt1HighlightShoulder does the same.

#ifndef KT1_HIGHLIGHT_SHOULDER_H
#define KT1_HIGHLIGHT_SHOULDER_H

#include <algorithm>

namespace KT1::HighlightShoulder {

constexpr float KNEE = 0.6f;    // DESIGN: lit brightness below which nothing changes
constexpr float WHITE = 2.8f;   // DESIGN: lit brightness that is full white: white paint facing the brightest map's sun

// the brightest channel after the shoulder; the whole colour is scaled by Peak(p) / p
inline float Peak(float p) {
	if (p <= KNEE) return p;
	const float over = std::min(p, WHITE) - KNEE;
	return KNEE + over / (1.0f + over * (1.0f / (1.0f - KNEE) - 1.0f / (WHITE - KNEE)));
}

} // namespace KT1::HighlightShoulder

#endif
