#pragma once
// 19-071: zoom-gated overlays. Floating overlays (reclaim labels) hide when the view is zoomed far out, as the
// unit bars do. The camera's own distance and its furthest fit give the share (Core::Input::FarShare); a stock camera
// (no "kardashev" state) never gates.

#include "Game/KT1/Core/Input/CameraFeel.h"
#include "Game/KT1/Host/HudMatchReads.h"

#include <optional>

namespace KT1::HudZoom {

constexpr float HIDE_SHARE = 0.55f;   // DESIGN: the share of the zoom range (0 play zoom, 1 whole map) from which these overlays hide

// UI16: the camera's distance to what it looks at, in elmos; none for a camera that keeps no distance
inline std::optional<float> Distance() {
	const auto c = HudMatch::CameraState();
	for (const char* key: {"dist", "height"})
		if (const auto at = c.state.find(key); at != c.state.end()) return at->second;
	return std::nullopt;
}

inline bool FarOut() {
	const auto c = HudMatch::CameraState();
	if (c.name != "kardashev") return false;
	const auto dist = c.state.find("dist"), fit = c.state.find("dMax");
	if (dist == c.state.end() || fit == c.state.end() || fit->second <= 0.0f) return false;
	return Core::Input::FarShare(dist->second, fit->second) >= HIDE_SHARE;
}

} // namespace KT1::HudZoom
