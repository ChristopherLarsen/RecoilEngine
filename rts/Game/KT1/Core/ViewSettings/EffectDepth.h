/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_CORE_VIEW_SETTINGS_EFFECT_DEPTH_H
#define KT1_CORE_VIEW_SETTINGS_EFFECT_DEPTH_H

#include <string_view>

namespace KT1::Core::View {

// RND-006 R8. A missing or disabled cut-off keeps every element.
// Only view-axis depth matters. The boundary itself is still visible.
inline bool EffectVisible(float depth, float cutoff, float scale) {
	return !(cutoff > 0.0f && scale > 0.0f && depth > cutoff * scale);
}

// PARITY (faf-re CEfxEmitter, CEfxTrailEmitter: viewport row 1; RND-006 R1): an effect's cut-off is compared with the width of the
// view at the effect's depth, not with the depth itself. The factor to use with a plain view depth: detail over the width that
// one elmo of depth adds. tanHalfHFov: tangent of half the horizontal field of view; 0 or less: unknown, the detail alone.
inline float EffectCutScale(float detail, float tanHalfHFov) {
	return tanHalfHFov > 0.0f ? detail / (2.0f * tanHalfHFov) : detail;
}

// The Fidelity option (0 low, 1 medium, 2 high). PARITY: an effect layer carries a flag per level and is not made at a level whose
// flag is off; every layer the data shows is on at the levels above its lowest one, so a lowest level stands for the three flags.
// CEG key "minSetting": "low", "medium" or "high"; absent or unknown: low (made at every level).
inline int FidelityLevel(std::string_view name) {
	if (name == "high") return 2;
	if (name == "medium") return 1;
	return 0;
}
inline bool EffectAtFidelity(int minLevel, int fidelity) { return fidelity >= minLevel; }

} // namespace KT1::Core::View

#endif
