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
