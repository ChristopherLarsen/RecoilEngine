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
// The launch ping is the original's nuke ping and has the attack cue (lua.nx2:lua/ui/game/nukelaunchping.lua, UI17, PNG-023).
// Empty: silent.
inline const char* PingCue(std::string_view kind, bool renewed = false) {
	if (renewed) return "";
	if (kind == "move") return "ui_ping_move";
	if (kind == "attack" || kind == "launch") return "ui_ping_attack";
	if (kind == "marker") return "ui_ping_marker";
	return "ui_ping";
}

// PARITY:19-071 worldview.lua uses the camera's target width for the on-screen ping ring.
inline bool ScreenPing(float target, float minimum, float maximum) {
	return maximum > minimum && target > (maximum - minimum) * 0.4f;
}

// PARITY: the original's ring and edge arrow colours: alert yellow, move blue, attack and nuke red, marker yellow
// (lua.nx2:lua/ui/game/OffScreenMarkerIndicator.lua:28-45, UI17, PNG-010, PNG-023).
inline std::array<float, 3> PingColour(std::string_view kind) {
	if (kind == "move") return {0.2f, 0.45f, 1.0f};
	if (kind == "attack" || kind == "launch") return {1.0f, 0.15f, 0.1f};
	if (kind == "need") return {0.55f, 0.75f, 1.0f};   // DESIGN: the Bulkhead look's fifth ping, "Need resources": the colour of Material
	return {1.0f, 0.9f, 0.1f};
}

// PARITY: seconds a ping is shown: 6 for alert, move and attack, 5 for a new marker, 10 for a launch.
inline float PingLife(std::string_view kind) {
	if (kind == "launch") return 10.0f;
	if (kind == "marker") return 5.0f;
	return 6.0f;
}

// PARITY: lua.nx2:lua/ui/controls/worldview.lua:1032-1067 (UI17, PNG-013): every non-marker ping, the viewer's own included,
// flashes the sender's score board row: hidden and shown 8 times at 0.4 s, 6.4 s in all.
constexpr float SCORE_FLASH_STEP = 0.4f;
constexpr int SCORE_FLASHES = 8;
constexpr float SCORE_FLASH_S = SCORE_FLASH_STEP * 2.0f * SCORE_FLASHES;
inline bool ScoreFlash(std::string_view kind) { return kind != "marker"; }
inline bool ScoreFlashOn(float age) {
	return age >= 0.0f && age < SCORE_FLASH_S && static_cast<int>(std::floor(age / SCORE_FLASH_STEP)) % 2 == 0;
}

// PARITY: lua.nx2:lua/ui/controls/worldview.lua:1073-1122 (UI17, PNG-005, PNG-012): a ping shows for its life in cycles of 1.2 s
// (6 s: 7.2 s), and so does its edge arrow. Each cycle starts two rings 0.2 s apart; a ring's picture grows from nothing to a
// quarter of the view height across in 1 s as it fades out.
constexpr float RING_CYCLE = 1.2f, RING_GAP = 0.2f, RING_GROW = 1.0f, RING_REACH = 0.25f;
inline float PingShown(std::string_view kind) { return PingLife(kind) * RING_CYCLE; }
struct PingRing { float reach = 0, alpha = 0; };   // reach: how wide the picture is, a share of the view height
inline std::vector<PingRing> PingRings(float age, float shown) {
	std::vector<PingRing> out;
	if (age < 0.0f || age >= shown) return out;
	const float in = std::fmod(age, RING_CYCLE);
	for (const float start: {0.0f, RING_GAP}) {
		const float t = in - start;
		if (t < 0.0f || t >= RING_GROW) continue;
		const float k = t / RING_GROW;
		out.push_back({k * RING_REACH, 1.0f - k});
	}
	return out;
}

// PARITY: lua.nx2:lua/SimPing.lua:13-31, 92-104 (UI17, PNG-007): a sign per kind lies 2 map units over the spot at every zoom for the
// ping's own life, its scale 0.4 with a swing of 0.2 at 3 radians a second; a marker has none.
constexpr float SIGN_OVER = 2.0f, SIGN_SCALE = 0.4f, SIGN_SWING = 0.2f, SIGN_RATE = 3.0f;
constexpr float SIGN_REACH = 11.3f;   // PARITY: map units from the middle to the side at scale 1 (meshes.nx2:meshes/game/ping_nuke_lod0.scm)
inline float SignHalf(float age, bool still) {   // map units
	return SIGN_REACH * (SIGN_SCALE + (still ? 0.0f : SIGN_SWING * std::sin(age * SIGN_RATE)));
}
// DESIGN: the Need ground sign has the panel's two resource colours baked in. Its rings keep the ping colour.
inline std::array<float, 3> PingSignColour(std::string_view kind) {
	if (kind == "need") return {1.0f, 1.0f, 1.0f};
	return PingColour(kind);
}
// DESIGN (owner 2026-12-31, playtest 1290 bug 35): a nuclear target is a still red ring with a thin border and a 20 % fill, and no
// icon. Its radius is the strategic missiles' outer ring.
constexpr float LAUNCH_RADIUS = 40.0f, LAUNCH_FILL = 0.2f, LAUNCH_BORDER = 2.0f;   // map units, opacity, pixels at scale 1
inline bool LaunchMark(std::string_view kind) { return kind == "launch"; }
inline const char* PingSign(std::string_view kind, float age) {   // empty: none
	if (kind == "marker" || LaunchMark(kind) || age < 0.0f || age >= PingLife(kind)) return "";
	if (kind == "move") return "LuaUI/skin/img/ping_move.png";
	if (kind == "attack") return "LuaUI/skin/img/ping_attack.png";
	if (kind == "need") return "LuaUI/skin/img/ping_need.png";
	return "LuaUI/skin/img/ping_alert.png";
}

// PARITY: lua.nx2:lua/ui/controls/worldview.lua:1136-1207 (UI17): a named marker is a frame centred on the spot over a 12 px square of
// its army's colour; its name is 14 px, green, on a dark plate centred 17 px below.
constexpr float MARKER_FILL = 12.0f, MARKER_NAME = 14.0f, MARKER_NAME_UNDER = 17.0f;
constexpr float MARKER_FRAME = 28.0f;   // DESIGN: our frame picture's side, px
constexpr std::array<float, 3> MARKER_GREEN{0.0f, 0.8f, 0.0f};

// The army whose pings and markers a viewer has: none in a spectator's full view. A change flushes and renews them.
inline int PingFocus(int team, bool spectator, bool fullView) { return spectator && fullView ? -1 : team; }

// PARITY: lua.nx2:lua/ui/controls/worldview.lua:1146-1186 (UI17, PNG-018, PNG-019): a left press on an own marker drags it,
// Ctrl with a right press deletes it. A drag within the click jitter leaves the marker where it was.
inline bool MarkerDeletes(int button, bool ctrl) { return button == 3 && ctrl; }   // DESIGN: 1 left, 3 right
inline bool MarkerDrags(int button) { return button == 1; }
inline bool MarkerClick(float dx, float dy) {
	constexpr float JITTER = 4.0f;   // DESIGN: screen pixels
	return std::hypot(dx, dy) <= JITTER;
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

// live pings: a ping of a kind has one arrow each, coloured by its kind, for the ping's shown time (PARITY: UI17, PNG-012);
// an alert's mark (no kind) near another refreshes it; the oldest goes past the cap
struct EdgePing { float x = 0, y = 0, z = 0, at = 0; std::string label; int team = -1, marker = -1; std::string kind; };
inline void AddEdgePing(std::vector<EdgePing>& list, EdgePing ping) {
	constexpr float MERGE = 600.0f;                    // PLACEHOLDER: elmos
	constexpr size_t CAP = 24;                         // PLACEHOLDER
	for (auto& p: list) {
		if (!ping.kind.empty() || !p.kind.empty()) continue;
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
