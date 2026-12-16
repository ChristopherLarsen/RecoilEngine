/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 HUD panels: pings at places, the arrow at the view's edge that points at one, and the reclaim label's size. No engine include.

#ifndef KT1_CORE_HUD_PANELS_PINGS_H
#define KT1_CORE_HUD_PANELS_PINGS_H

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace KT1::Core::HudPanels {

// UI-GAP-027-L: a live observer has no army feed. A replay follows the viewed army.
inline bool ReceivesPing(bool spectator, bool replay, bool own, bool fromAlly, bool toAlly) {
	return (!spectator || replay) && (own || (fromAlly && toAlly));
}

// PARITY:19-071 worldview.lua uses the camera's target width for the on-screen ping ring.
inline bool ScreenPing(float target, float minimum, float maximum) {
	return maximum > minimum && target > (maximum - minimum) * 0.4f;
}

// The grab radius is deliberately generous. Only click jitter counts as a deletion.
inline bool MarkerClick(float dx, float dy) {
	constexpr float JITTER = 4.0f;   // DESIGN: screen pixels
	return std::hypot(dx, dy) <= JITTER;
}

inline float PingPulse(float age) {
	return std::clamp(1.0f - std::fmod(std::max(0.0f, age), 1.0f), 0.0f, 1.0f);   // DESIGN: one pulse a second
}

// The ping bar takes one click. A cancelled press is still consumed, so it cannot issue an order.
class PingButton {
public:
	void Toggle(const char* kind, bool allowed) {
		armed = allowed && armed != kind ? kind : "";
	}
	void Cancel() { armed.clear(); }
	std::optional<std::string> Press(int button, bool allowed) {
		if (!allowed) Cancel();
		if (armed.empty() || (button != 1 && button != 3)) return std::nullopt;   // DESIGN: left places, right cancels
		if (button == 3) Cancel();
		return std::exchange(armed, "");
	}
	bool Armed() const { return !armed.empty(); }
private:
	std::string armed;
};

// hud.TextPx: UI scale sizes everything, the text size only the fonts; never below the smallest font
inline float TextPx(float base, float scale, std::string_view textSize) {
	constexpr float LEAST = 12.0f, LARGE = 1.15f, LARGER = 1.3f;   // DESIGN (2026-10-28, G-22)
	const float size = textSize == "large" ? LARGE : textSize == "larger" ? LARGER : 1.0f;
	return std::max(LEAST, std::floor(base * scale * size + 0.5f));   // DESIGN: rounding
}
inline float ReclaimSize(float metal) {                // grows with the value
	constexpr float BASE = 11.0f, STEP = 1.5f, MOST = 22.0f;   // PLACEHOLDER
	return std::min(MOST, BASE + std::log(metal + 1.0f) * STEP);
}

// live pings: one near another refreshes it (one arrow a place), the oldest goes past the cap
struct EdgePing { float x = 0, y = 0, z = 0, at = 0; std::string label; int team = -1; };
inline void AddEdgePing(std::vector<EdgePing>& list, EdgePing ping) {
	constexpr float MERGE = 600.0f;                    // PLACEHOLDER: elmos
	constexpr size_t CAP = 24;                         // PLACEHOLDER
	for (auto& p: list) {
		const float dx = p.x - ping.x, dz = p.z - ping.z;
		if (dx * dx + dz * dz >= MERGE * MERGE) continue;
		p = std::move(ping);
		return;
	}
	if (list.size() >= CAP) list.erase(list.begin());
	list.push_back(std::move(ping));
}

struct EdgeArrow { float x = 0, y = 0, angle = 0; };   // radians
// where the line from the view's centre to a point off the view (behind: the point is behind the camera) meets the margin
inline EdgeArrow AtEdge(float sx, float sy, bool behind, float width, float height, float margin) {
	constexpr float HALF = 0.5f, LEAST = 1e-3f;        // DESIGN: the centre; no division by nothing
	const float cx = width * HALF, cy = height * HALF;
	const float turn = behind ? -1.0f : 1.0f, dx = (sx - cx) * turn, dy = (sy - cy) * turn;
	const float k = std::min((cx - margin) / std::max(std::fabs(dx), LEAST), (cy - margin) / std::max(std::fabs(dy), LEAST));
	return {cx + dx * k, cy + dy * k, std::atan2(dy, dx)};
}

} // namespace KT1::Core::HudPanels

#endif
