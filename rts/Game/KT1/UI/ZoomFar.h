#pragma once
// How far out the view is, for the overlays that depend on it

#include "Game/KT1/Core/Input/CameraFeel.h"
#include "Game/KT1/Host/HudMatchReads.h"

#include <optional>

namespace KT1::HudZoom {

// UI16: the camera's distance to what it looks at, in elmos; none for a camera that keeps no distance
inline std::optional<float> Distance() {
	const auto c = HudMatch::CameraState();
	for (const char* key: {"dist", "height"})
		if (const auto at = c.state.find(key); at != c.state.end()) return at->second;
	return std::nullopt;
}

// the visible width in map units, as the zoom options count it; none for a stock camera
inline std::optional<float> Width() {
	const auto c = HudMatch::CameraState();
	const auto at = c.state.find("zoom");
	return c.name == "kardashev" && at != c.state.end() ? std::optional(at->second) : std::nullopt;
}

// 19-071, the option overlayzoom: floating labels and ping rings hide this far out (limit 0: never). A stock camera never hides them
inline bool OverlaysHidden(float limit) { return limit > 0.0f && Core::Input::OverlaysHidden(Width().value_or(0.0f), limit); }

} // namespace KT1::HudZoom
