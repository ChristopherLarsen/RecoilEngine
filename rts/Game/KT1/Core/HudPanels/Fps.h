/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The frame rate graph and the quiet panels' rules (LuaUI/hud/d_logic.lua). No engine include.

#ifndef KT1_CORE_HUD_PANELS_FPS_H
#define KT1_CORE_HUD_PANELS_FPS_H

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace KT1::Core::HudPanels {

// the graph's top: the larger of 60 and the highest sample rounded up to 30, so a steady 60 sits at the top line
inline float FpsTop(const std::vector<float>& samples) {
	constexpr float LEAST = 60.0f, STEP = 0.5f * LEAST;   // DESIGN: frames a second
	float hi = LEAST;
	for (const float v: samples) hi = std::max(hi, v);
	return std::ceil(hi / STEP) * STEP;
}
// bar heights (whole dp, 0 to height) for count samples, oldest first; the newest sample is the last bar
inline std::vector<int> FpsBars(const std::vector<float>& samples, int count, int height) {
	const float top = FpsTop(samples);
	std::vector<int> out(count, 0);
	const int have = std::min(static_cast<int>(samples.size()), count);
	for (int i = 0; i < have; ++i) {
		const float v = samples[samples.size() - have + i];
		out[count - have + i] = static_cast<int>(std::floor(std::clamp(v / top, 0.0f, 1.0f) * static_cast<float>(height) + 0.5f));   // DESIGN: rounding
	}
	return out;
}
inline std::optional<std::pair<float, float>> LeastAndMean(const std::vector<float>& samples) {
	if (samples.empty()) return std::nullopt;
	float sum = 0.0f;
	for (const float v: samples) sum += v;
	return std::pair{*std::min_element(samples.begin(), samples.end()), sum / static_cast<float>(samples.size())};
}

struct Bounds { float left = 0, top = 0, right = 0, bottom = 0; };
inline float Distance(float x, float y, const Bounds& b) {   // 0 inside
	return std::hypot(std::max({b.left - x, 0.0f, x - b.right}), std::max({b.top - y, 0.0f, y - b.bottom}));
}
constexpr float QUIET_NEAR_DP = 80.0f;    // DESIGN: 5 rem at 16 dp

} // namespace KT1::Core::HudPanels

#endif
