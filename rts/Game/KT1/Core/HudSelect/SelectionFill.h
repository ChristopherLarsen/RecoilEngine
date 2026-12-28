/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 drag selection. The caller already has a valid world rectangle.
#pragma once

#include <algorithm>

namespace KT1::Core::HudSelect {

constexpr float FillAlpha(float outline, bool held, bool armed) {
	// DESIGN: keep the terrain and the units legible under a tenth of the outline opacity.
	if (!held || armed || !(outline > 0.0f)) return 0.0f;
	return std::min(1.0f, outline) * 0.1f;
}

} // namespace KT1::Core::HudSelect
