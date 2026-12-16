/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 HUD panels: a player's camera focus shared with observers, and whether a focus is off the view. No engine include.

#ifndef KT1_CORE_HUD_PANELS_CAMERA_SHARE_H
#define KT1_CORE_HUD_PANELS_CAMERA_SHARE_H

#include <charconv>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace KT1::Core::HudPanels {

constexpr float CAM_SEND_EVERY = 0.21f;     // DESIGN: seconds between sends while the focus or distance moves
constexpr float CAM_HEARTBEAT = 2.05f;      // DESIGN: seconds between sends standing still
constexpr float CAM_LIVE_FOR = 3.05f;       // DESIGN: seconds unseen before a camera is dropped
constexpr float CAM_SMOOTH = 0.11f;         // DESIGN: the share of the way to the latest focus closed each frame
constexpr float CAM_LABEL_LIFT = 30.5f;     // DESIGN: px above the focus
constexpr float CAM_LABEL_FONT = 12.5f;     // DESIGN: px
constexpr float CAM_EDGE_MARGIN = 28.5f;    // DESIGN: px from the view's edge
constexpr float CAM_ARROW_TIP = 16.5f;      // DESIGN: px
constexpr float CAM_CLICK_REACH = 20.5f;    // DESIGN: px around an edge arrow
constexpr float CAM_GLIDE = 0.31f;          // DESIGN: seconds to the clicked focus, none with reduced motion
constexpr float CAM_MAP_RING = 150.5f;      // DESIGN: elmos on the overview map

struct CamView { int player = 0; float x = 0, z = 0, dist = 0, at = 0, cx = 0, cz = 0; };   // focus, when seen, the drawn focus

inline bool CanFollow(bool observer, bool replay, bool fullView, int focusTeam, int senderTeam) {
	return observer && !replay && senderTeam >= 0 && (fullView || focusTeam == senderTeam);
}
inline bool InsideMap(float x, float z, float width, float depth) {
	return x >= 0 && z >= 0 && x < width && z < depth;
}
inline std::optional<CamView> ParseCursor(std::string_view text, int player, float width, float depth, float now) {
	constexpr std::string_view PREFIX = "kt1cur:";
	if (!text.starts_with(PREFIX)) return {};
	const char* end = text.data() + text.size();
	int x = 0, z = 0;
	const auto first = std::from_chars(text.data() + PREFIX.size(), end, x);
	if (first.ec != std::errc{} || first.ptr == end || *first.ptr != ':') return {};
	const auto last = std::from_chars(first.ptr + 1, end, z);
	if (last.ec != std::errc{} || last.ptr != end) return {};
	const float px = static_cast<float>(x), pz = static_cast<float>(z);
	if (!InsideMap(px, pz, width, depth)) return {};
	return CamView{player, px, pz, 0, now, px, pz};
}

inline bool Due(float now, float lastAt, bool changed) {
	return now - lastAt >= (changed ? CAM_SEND_EVERY : CAM_HEARTBEAT);
}
inline bool Live(float now, float at) { return now - at < CAM_LIVE_FOR; }
inline bool Live(const CamView& view, float now) { return Live(now, view.at); }

inline std::pair<float, float> StepToward(float cx, float cz, float tx, float tz) {
	return {cx + CAM_SMOOTH * (tx - cx), cz + CAM_SMOOTH * (tz - cz)};
}
inline std::pair<float, float> StepToward(CamView& view) {
	const auto stepped = StepToward(view.cx, view.cz, view.x, view.z);
	view.cx = stepped.first;
	view.cz = stepped.second;
	return stepped;
}

inline std::string FormatCam(float x, float z, float dist) {
	return "kt1cam:" + std::to_string(static_cast<int>(x)) + ":" + std::to_string(static_cast<int>(z)) + ":" + std::to_string(static_cast<int>(dist));
}
inline std::string FormatCam(const CamView& view) { return FormatCam(view.x, view.z, view.dist); }

inline std::optional<CamView> ParseCam(std::string_view text, int player = 0, float at = 0.0f) {
	constexpr std::string_view PREFIX = "kt1cam:";
	if (!text.starts_with(PREFIX)) return std::nullopt;
	std::string_view rest = text.substr(PREFIX.size());
	int values[3] = {};
	for (int i = 0; i < 3; ++i) {
		const auto colon = rest.find(':');
		if (i < 2 && colon == std::string_view::npos) return std::nullopt;
		if (i == 2 && colon != std::string_view::npos) return std::nullopt;
		const std::string_view token = i < 2 ? rest.substr(0, colon) : rest;
		if (token.empty()) return std::nullopt;
		int value = 0;
		const auto parsed = std::from_chars(token.data(), token.data() + token.size(), value);
		if (parsed.ec != std::errc() || parsed.ptr != token.data() + token.size()) return std::nullopt;
		values[i] = value;
		if (i < 2) rest = rest.substr(colon + 1);
	}
	const float x = static_cast<float>(values[0]), z = static_cast<float>(values[1]);
	return CamView{player, x, z, static_cast<float>(values[2]), at, x, z};
}

// behind the camera (z past 1) or off the rectangle
inline bool Outside(float sx, float sy, float z, float width, float height) {
	return z > 1.0f || sx < 0.0f || sy < 0.0f || sx > width || sy > height;
}

} // namespace KT1::Core::HudPanels

#endif
