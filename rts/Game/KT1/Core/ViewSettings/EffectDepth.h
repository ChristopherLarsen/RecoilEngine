/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_CORE_VIEW_SETTINGS_EFFECT_DEPTH_H
#define KT1_CORE_VIEW_SETTINGS_EFFECT_DEPTH_H

namespace KT1::Core::View {

// RND-006 R8. A missing or disabled cut-off keeps every element.
// Only view-axis depth matters. The boundary itself is still visible.
inline bool EffectVisible(float depth, float cutoff, float scale) {
	return !(cutoff > 0.0f && scale > 0.0f && depth > cutoff * scale);
}

} // namespace KT1::Core::View

#endif
