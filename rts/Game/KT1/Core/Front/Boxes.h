/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the one launch screen's layout and stages (code/LuaUI/frontend/loading/boxes.lua, loading.lua; owner
// 2026-11-14): the title, a row of stage boxes, one line of text, the tip panel, a match's player cards. Every painter of
// the launch draws from these numbers so the hand-overs line up; tools/launch/play.ps1 copies them. No engine include.
// Lengths are dp of a 1080-high frame, measured from its top; x from its centre. All DESIGN.

#ifndef KT1_CORE_FRONT_BOXES_H
#define KT1_CORE_FRONT_BOXES_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace KT1::Core::Front::Boxes {

constexpr float FRAME_H = 1080.0f;
constexpr float TITLE_Y = 390.0f, TITLE_SIZE = 64.0f, TITLE_TRACK = 6.0f;
constexpr float MAP_Y = 450.0f, MAP_SIZE = 20.0f, MAP_TRACK = 3.0f;
constexpr float BAR_TOP = 510.0f, BAR_BOTTOM = 520.0f, BAR_INSET = 2.0f;
constexpr float LABEL_Y = 545.0f, LABEL_SIZE = 14.0f, LABEL_TRACK = 2.0f;
constexpr float BOX_W = 190.0f, BOX_GAP = 18.0f;
constexpr float LINE_Y = 592.0f, LINE_SIZE = 18.0f;
constexpr float TIP_TOP = 630.0f, TIP_BOTTOM = 730.0f, TIP_HALF = 420.0f, TIP_PAD = 16.0f;
constexpr float TIP_LABEL_Y = 22.0f, TIP_LABEL_SIZE = 12.0f, TIP_LABEL_TRACK = 2.0f;
constexpr float TIP_TEXT_Y = 54.0f, TIP_TEXT_SIZE = 18.0f, TIP_LINE = 26.0f, TIP_SECONDS = 7.0f;
constexpr int TIP_LINES = 3;
constexpr float NOTICE_Y = 540.0f, NOTICE_HALF = 214.0f, NOTICE_HALF_H = 32.0f, NOTICE_PAD = 40.0f;   // the wait for other players, mid-window
constexpr float CREDIT_X = 930.0f, CREDIT_Y = 1052.0f, CREDIT_SIZE = 13.0f;
constexpr float LOGO_H = 26.0f, LOGO_GAP = 8.0f, LOGO_ASPECT = 262.0f / 128.0f;
constexpr float STAMP_Y = 1004.0f, STAMP_SIZE = 12.0f, BUILD_Y = 1026.0f, BUILD_SIZE = 11.0f;
constexpr float HATCH = 7.0f, STARS = 512.0f;                     // the tiles' own sizes, px
constexpr float CUT = 14.0f;
constexpr float CARD_PAD = 10.0f, CARD_SWATCH = 14.0f, CARD_NAME_X = 32.0f, CARD_STATE_ROOM = 130.0f, CARD_SWATCH_SHARE = 0.45f;
constexpr float CARD_NAME_TRACK = 1.0f, CARD_STATE_TRACK = 2.0f;
constexpr float FACE = 40.0f, FACE_MIN = 24.0f, FACE_MAX = 160.0f;   // the size the faces are loaded at

struct Colour { float r = 0, g = 0, b = 0, a = 1; };
// "#rrggbb" or "#rrggbbaa"
inline Colour Hex(const std::string& text, const Colour& fallback) {
	unsigned v[4] = {0, 0, 0, 255};
	if (text.size() < 7 || text[0] != '#' || std::sscanf(text.c_str(), "#%2x%2x%2x%2x", &v[0], &v[1], &v[2], &v[3]) < 3) return fallback;
	const auto part = [](unsigned x) { return static_cast<float>(x) / 255.0f; };
	return {part(v[0]), part(v[1]), part(v[2]), part(v[3])};
}

enum class State { Waiting, Active, Done };
struct Stage { const char* label; int last; };                    // last: the load step that ends it; -1: none does
struct Box { const char* label; State state; };
constexpr std::array<Stage, 5> BOOT = {{{"boot.stage.startup", 0}, {"boot.stage.rules", 4}, {"boot.stage.world", 6}, {"boot.stage.interface", 9}, {"boot.stage.ready", 10}}};
constexpr std::array<Stage, 5> MATCH = {{{"match.stage.map", 5}, {"match.stage.units", 8}, {"boot.stage.interface", 10}, {"match.stage.players", -1}, {"boot.stage.ready", -1}}};
constexpr int PLAYERS = 3, READY = 4;
using Row = std::array<Box, 5>;

// the left edge of a box of the row
inline float BoxX(int i) {
	const float n = static_cast<float>(BOOT.size());
	return -(n * BOX_W + (n - 1.0f) * BOX_GAP) / 2.0f + static_cast<float>(i) * (BOX_W + BOX_GAP);
}
// step: the load steps reached; finished: this machine has loaded; allIn: so has everybody
inline Row States(const std::array<Stage, 5>& list, int step, bool finished, bool allIn) {
	Row out{};
	bool active = false;
	for (int i = 0; i < static_cast<int>(list.size()); ++i) {
		const bool done = list[i].last >= 0 ? (step >= list[i].last || finished) : (i == PLAYERS && finished && allIn);
		out[i] = {list[i].label, done ? State::Done : active ? State::Waiting : State::Active};
		if (!done) active = true;
	}
	return out;
}
// the first k done and the next active; below 0: all wait
inline Row Fixed(const std::array<Stage, 5>& list, int k) {
	Row out{};
	for (int i = 0; i < static_cast<int>(list.size()); ++i)
		out[i] = {list[i].label, k < 0 || i > k ? State::Waiting : i == k ? State::Active : State::Done};
	return out;
}
// the row a cover shows for a restart: the screen's that comes next, unfilled; false: none
inline bool ForKind(const std::string& kind, Row& out) {
	if (kind == "menu") {
		out = Fixed(BOOT, -1);
		out[0].state = State::Done;
		return true;
	}
	if (kind != "start" && kind != "join" && kind != "load" && kind != "replay") return false;
	out = Fixed(MATCH, -1);
	return true;
}

// how far the load is, from the engine's own messages
struct Progress {
	// In CGame::Load order. Saved games include both Synced and Unsynced variants of the Lua stages.
	static constexpr std::array<const char*, 10> STEPS = {"Parsing Map Information", "Loading GameData Definitions", "Loading Sound", "Loading Weapon Definitions",
		"Loading Feature Definitions", "Loading Map Tile", "LuaRules", "LuaGaia", "Loading LuaUI", "Loading complete"};
	static constexpr int LAST = static_cast<int>(STEPS.size());
	static constexpr float UNKNOWN = 0.3f, LEAST = 0.02f, MOST = 0.98f;
	int step = 0, unknown = 0;
	bool waiting = false;

	void Message(const std::string& text) {
		std::string low = text;
		for (char& c: low) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
		if (low.find("waiting") != std::string::npos) waiting = true;
		for (int i = 0; i < LAST; ++i) {
			if (text.find(STEPS[i]) == std::string::npos) continue;
			if (i + 1 > step) {
				step = i + 1;
				unknown = 0;
			}
			return;
		}
		// Texture batches and path-cache updates can repeat. Stay below the next milestone.
		unknown = std::min(unknown + 1, 3);
	}
	bool Finished() const { return waiting || step >= LAST; }
	int Step() const { return waiting ? LAST : step; }
	int Percent() const {
		const float f = Finished() ? 1.0f : std::clamp((static_cast<float>(step) + static_cast<float>(unknown) * UNKNOWN) / static_cast<float>(LAST + 1), LEAST, MOST);
		return static_cast<int>(std::floor(f * 100.0f + 0.5f));
	}
};

// a match's player cards: one a row, shrunk together to fit above the build stamp, then a last row that counts the rest
struct Cards {
	static constexpr float TOP = 760.0f, BOTTOM = 990.0f, W = 420.0f, H = 32.0f, GAP = 6.0f, H_MIN = 20.0f, W_MAX = 900.0f, GAP_MIN = 2.0f;
	static constexpr float NAME = 15.0f, STATE = 12.0f, NAME_MIN = 11.0f, STATE_MIN = 9.0f, SCALE_MIN = 0.5f, SCALE_MAX = 2.0f;
	float w, h = 0, gap = 0, name, state;
	int shown, more = 0;

	Cards(int n, float scale) {
		const float k = std::clamp(scale, SCALE_MIN, SCALE_MAX), room = BOTTOM - TOP;
		w = std::min(W_MAX, W * k);
		h = H * k;
		gap = GAP * k;
		const float need = static_cast<float>(n) * h + static_cast<float>(std::max(0, n - 1)) * gap;
		if (n > 0 && need > room) {
			h *= room / need;
			gap *= room / need;
		}
		shown = n;
		if (h < H_MIN) {
			h = H_MIN;
			gap = std::max(GAP_MIN, GAP * H_MIN / H);
			shown = std::max(1, static_cast<int>(std::floor((room + gap) / (h + gap))));
			if (shown < n) --shown;
		}
		more = n - shown;
		name = std::max(NAME_MIN, NAME * h / H);
		state = std::max(STATE_MIN, STATE * h / H);
	}
	float Y(int i) const { return TOP + static_cast<float>(i) * (h + gap); }
};

// the UTF-8 characters of a text
inline std::vector<std::string> Chars(std::string_view s) {
	std::vector<std::string> out;
	for (const char c: s) {
		if ((static_cast<unsigned char>(c) & 0xC0u) == 0x80u && !out.empty()) out.back() += c;
		else out.emplace_back(1, c);
	}
	return out;
}
inline std::string Upper(std::string s) {
	for (char& c: s) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
	return s;
}
// "uiscale = 125" in the text of the HUD's profile; 1: none
inline float UiScale(const std::string& profile) {
	for (size_t at = profile.find("uiscale"); at != std::string::npos; at = profile.find("uiscale", at + 1)) {
		int percent = 0;
		if (std::sscanf(profile.c_str() + at, "uiscale%*[\"] ] = %d", &percent) == 1 || std::sscanf(profile.c_str() + at, "uiscale = %d", &percent) == 1)
			return std::clamp(static_cast<float>(percent) / 100.0f, Cards::SCALE_MIN, Cards::SCALE_MAX);
	}
	return 1.0f;
}

} // namespace KT1::Core::Front::Boxes

#endif
