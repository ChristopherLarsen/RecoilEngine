/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 HUD panels: pings at places, the arrow at the view's edge that points at one, and the reclaim label's size. No engine include.

#ifndef KT1_CORE_HUD_PANELS_PINGS_H
#define KT1_CORE_HUD_PANELS_PINGS_H

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace KT1::Core::HudPanels {

// UI-GAP-027-L: a live observer has no army feed. A replay follows the viewed army.
inline bool ReceivesPing(bool spectator, bool replay, bool own, bool fromAlly, bool toAlly, bool launch = false, bool fullView = false) {
	if (spectator && fullView) return false;   // PARITY:DS-000214 no army is followed: the original clears the pings and markers
	if (launch && replay) return false; // UI-184: the automatic target alert belongs to live play only.
	return (!spectator || replay) && (own || (fromAlly && toAlly));
}

// PARITY: the original plays one cue per ping kind (alert, move, attack, marker) once per ping and none for a renewed one.
// The launch ping is KT1's own and shares the alert cue. Empty: silent.
inline const char* PingCue(std::string_view kind, bool renewed = false) {
	if (renewed) return "";
	if (kind == "move") return "ui_ping_move";
	if (kind == "attack") return "ui_ping_attack";
	if (kind == "marker") return "ui_ping_marker";
	return "ui_ping";
}

// PARITY:19-071 worldview.lua uses the camera's target width for the on-screen ping ring.
inline bool ScreenPing(float target, float minimum, float maximum) {
	return maximum > minimum && target > (maximum - minimum) * 0.4f;
}

// PARITY: the original's ring colours: alert yellow, move blue, attack red, marker yellow (launch as alert).
inline std::array<float, 3> PingColour(std::string_view kind) {
	if (kind == "move") return {0.2f, 0.45f, 1.0f};
	if (kind == "attack") return {1.0f, 0.15f, 0.1f};
	return {1.0f, 0.9f, 0.1f};
}

// PARITY: seconds a ping is shown: 6 for alert, move and attack, 5 for a new marker, 10 for a launch.
inline float PingLife(std::string_view kind) {
	if (kind == "launch") return 10.0f;
	if (kind == "marker") return 5.0f;
	return 6.0f;
}

// PARITY: a non-marker ping from another army marks the sender's score board row. The original announces at the row;
// ours blinks it twice a second for SCORE_FLASH_S. PLACEHOLDER: the length.
constexpr float SCORE_FLASH_S = 2.0f;
inline bool ScoreFlash(std::string_view kind, bool own) { return !own && kind != "marker"; }
inline bool ScoreFlashOn(float age) { return age >= 0.0f && age < SCORE_FLASH_S && std::fmod(age * 2.0f, 1.0f) < 0.5f; }

// The army whose pings and markers a viewer has: none in a spectator's full view. A change flushes and renews them.
inline int PingFocus(int team, bool spectator, bool fullView) { return spectator && fullView ? -1 : team; }

// The grab radius is deliberately generous. Only click jitter counts as a deletion.
inline bool MarkerClick(float dx, float dy) {
	constexpr float JITTER = 4.0f;   // DESIGN: screen pixels
	return std::hypot(dx, dy) <= JITTER;
}

inline float PingPulse(float age) {
	return std::clamp(1.0f - std::fmod(std::max(0.0f, age) * 2.0f, 1.0f), 0.0f, 1.0f);   // PARITY: two pulses a second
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
	const std::string& Kind() const { return armed; }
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
struct EdgePing { float x = 0, y = 0, z = 0, at = 0; std::string label; int team = -1, marker = -1; };
inline void AddEdgePing(std::vector<EdgePing>& list, EdgePing ping) {
	constexpr float MERGE = 600.0f;                    // PLACEHOLDER: elmos
	constexpr size_t CAP = 24;                         // PLACEHOLDER
	for (auto& p: list) {
		if (p.team != ping.team || p.marker >= 0 || ping.marker >= 0) continue;
		const float dx = p.x - ping.x, dz = p.z - ping.z;
		if (dx * dx + dz * dz >= MERGE * MERGE) continue;
		p = std::move(ping);
		return;
	}
	if (list.size() >= CAP) list.erase(list.begin());
	list.push_back(std::move(ping));
}

// Edits keep the original expiry. Renewals must not revive an old indicator.
inline void ChangeEdgeMarker(std::vector<EdgePing>& list, std::string_view op, EdgePing ping) {
	auto it = std::find_if(list.begin(), list.end(), [&](const EdgePing& p) {
		return p.team == ping.team && p.marker == ping.marker;
	});
	if (it == list.end()) {
		if (op == "add") AddEdgePing(list, std::move(ping));
	} else if (op == "del") {
		list.erase(it);
	} else {
		ping.at = it->at;
		*it = std::move(ping);
	}
}

struct EdgeArrow { float x = 0, y = 0, angle = 0; };   // radians
// where the line from the view's centre to a point off the view (behind: the point is behind the camera) meets the margin
inline EdgeArrow AtEdge(float sx, float sy, bool behind, float width, float height, float margin) {
	constexpr float HALF = 0.5f, LEAST = 1e-3f;        // DESIGN: the centre; no division by nothing
	const float cx = width * HALF, cy = height * HALF;
	const float turn = behind ? -1.0f : 1.0f, dx = (sx - cx) * turn, dy = (sy - cy) * turn;
	if (std::fabs(dx) < LEAST && std::fabs(dy) < LEAST) return {cx, margin, std::atan2(-1.0f, 0.0f)};
	const float k = std::min((cx - margin) / std::max(std::fabs(dx), LEAST), (cy - margin) / std::max(std::fabs(dy), LEAST));
	return {cx + dx * k, cy + dy * k, std::atan2(dy, dx)};
}

// Keep click targets on the same sight line, clear of panels consuming the click.
struct EdgePanel { float x, y, width, height; };
inline EdgeArrow ClearPanels(EdgeArrow arrow, float width, float height, float pad, const std::vector<EdgePanel>& panels) {
	const float cx = width * 0.5f, cy = height * 0.5f;
	const float dx = arrow.x - cx, dy = arrow.y - cy;
	for (size_t pass = 0; pass < panels.size(); ++pass) {
		bool moved = false;
		for (const auto& p: panels) {
			const float l = p.x - pad, r = p.x + p.width + pad, b = p.y - pad, t = p.y + p.height + pad;
			constexpr float epsilon = 0.001f; // subpixel intersections with an already cleared edge
			if (arrow.x <= l + epsilon || arrow.x >= r - epsilon || arrow.y <= b + epsilon || arrow.y >= t - epsilon) continue;
			const float tx = dx == 0 ? 0 : ((dx > 0 ? l : r) - cx) / dx;
			const float ty = dy == 0 ? 0 : ((dy > 0 ? b : t) - cy) / dy;
			const float scale = std::max(tx, ty);
			if (scale <= 0) continue;  // a panel containing the view centre
			arrow.x = cx + scale * dx;
			arrow.y = cy + scale * dy;
			moved = true;
		}
		if (!moved) break;
	}
	return arrow;
}

} // namespace KT1::Core::HudPanels

#endif
