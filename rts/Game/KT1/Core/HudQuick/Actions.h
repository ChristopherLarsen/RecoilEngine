/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include "Game/KT1/Core/Common/DetMath.h"

#include <algorithm>
#include <map>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace KT1::Core::HudQuick {

// REQ UI-GAP-014 v2 R1-R6. A recycled unit ID must receive a new place at the end of the cycle.
class CreationOrder {
public:
	void Observe(int unit) {
		if (ranks.try_emplace(unit, next).second) ++next;
	}
	void Forget(int unit) { ranks.erase(unit); }
	bool Knows(int unit) const { return ranks.contains(unit); }
	int Rank(int unit) const { return ranks.at(unit); }
private:
	std::map<int, int> ranks;
	int next = 1;   // DESIGN: the cursor starts before the first rank
};

class Cursor {
public:
	void Consider(int value, int rank, int after) {
		if (!first) first = value;
		if (!next && rank > after) next = value;
	}
	const std::optional<int>& First() const { return first; }
	int Next() const { return next ? *next : *first; }
private:
	std::optional<int> first;
	std::optional<int> next;
};

struct ClickPlan {
	int focus;
	bool advance;
	bool all;
	bool zoom;
	bool screen;
};

enum class Button { Left, Right, Middle };

inline std::optional<ClickPlan> Click(Cursor cursor, Button button, bool original, bool twice, bool shift, bool middle) {
	if (original) {
		if (button == Button::Middle && !middle) return std::nullopt;
		const bool screen = button == Button::Middle;
		return ClickPlan{cursor.Next(), true, screen || twice, button == Button::Right, screen};
	}
	const bool all = shift || twice;
	return ClickPlan{all ? *cursor.First() : cursor.Next(), !all, all, true, false};
}

// Main buttons and individual flyout rows each have their own cursor.
class ClickState {
public:
	// The commander icon advertises the next ordinary click, even if the last
	// focus died or the pointer left the tile between clicks. Lists sort by ID.
	int NextFocus(const std::vector<int>& units) const {
		const auto next = std::upper_bound(units.begin(), units.end(), after);
		return next == units.end() ? units.front() : *next;
	}
	void Leave() { last.reset(); }
	std::optional<ClickPlan> Take(const std::vector<int>& units, Button button, bool original, bool shift, bool middle, float now, float window) {
		if (units.empty()) return std::nullopt;
		Cursor cursor;
		for (const int u: units) cursor.Consider(u, u, after);
		const bool twice = last == button && now - at < window;
		const auto plan = Click(cursor, button, original, twice, shift, middle);
		if (!plan) return std::nullopt;
		if (plan->advance) after = plan->focus;
		if (twice) last.reset();
		else last = button;
		at = now;
		return plan;
	}
private:
	int after = -1;   // unit zero is selectable too
	std::optional<Button> last;
	float at = 0.0f;
};

inline float FacePriority(float tier, std::string_view domain, bool experimental, bool factory) {
	if (!factory) return tier;
	// REQ: BATCH4 follow-up #14. At equal tech land beats air, which beats naval.
	const int domainRank = domain == "land" ? 3 : domain == "air" ? 2 : domain == "naval" ? 1 : 0;
	return (experimental ? 0.0f : 100.0f * tier) + domainRank;
}

class RankedChoice {
public:
	void Consider(int unit, float rank) {
		if (!best || rank > priority) {
			best = unit;
			priority = rank;
		}
	}
	std::optional<int> best;
private:
	float priority = 0.0f;
};

struct Placement {
	float top;
	float fit;
};

inline Placement Place(float height, float scale, float lo, float hi, int kinds) {
	// DESIGN: LuaUI/Widgets/hud_quick.lua; the role of each size matches the released RCSS.
	constexpr float gap = 8.0f, pad = 4.0f, button = 44.0f, space = 4.0f;
	const float visualPad = pad * scale;
	const float full = 2.0f * visualPad + kinds * (button * scale) + ((kinds - 1) * space) * scale;
	const float latest = DetMath::Floor(hi - (gap + 2.0f * pad + button) * scale);
	const float top = DetMath::RoundHalfUp(std::max(lo + gap * scale, std::min(latest, (height - full) / 2.0f)));
	const float fit = std::max(0.0f, DetMath::Floor(((hi - gap * scale) - top - 2.0f * visualPad + space * scale)
		/ ((button + space) * scale) + 0.001f));
	return {top, fit};
}

using Obstacles = std::vector<std::pair<float, float>>;
inline Placement FreeBand(float height, float scale, float bottom, int kinds, Obstacles occupied) {
	// Floating score, map and chat windows can be above or below the strip.
	// Compare free gaps using the usual pin wherever it fits.
	std::sort(occupied.begin(), occupied.end());
	float lo = 0;
	Placement best{};
	const auto consider = [&](float hi) {
		const auto p = Place(height, scale, lo, std::min(hi, bottom), kinds);
		if (p.fit > best.fit) best = p;
	};
	for (const auto& [start, end]: occupied) {
		if (start > lo) consider(start);
		lo = std::max(lo, end);
	}
	consider(bottom);
	return best;
}

// PARITY: faf-re sim/CCommandLuaFunctionRegistrations.cpp:3470-3478, render/camera/CameraImpl.cpp:2560-2627 (OR13): an idle key
// frames the unit's box widened by cam_EntityBoxExpand, 20 map units, each side
inline constexpr float FRAME_EXPAND = 20.0f * 8.0f;   // PARITY: cam_EntityBoxExpand 20; DESIGN: 8 elmos a map unit
struct FrameBox { float x0 = 0.0f, z0 = 0.0f, x1 = 0.0f, z1 = 0.0f; };
inline FrameBox FrameOf(float x, float z, float radius = 0.0f, float expand = FRAME_EXPAND) {
	const float r = std::max(radius, 0.0f) + expand;
	return {x - r, z - r, x + r, z + r};
}

// PARITY: faf-re sim/IdleUnitSelector.cpp:129-173, 0x00865540 (OR13): the key that goes to the nearest idle engineer moves the camera
// in steps. The first press only selects; the next brings the camera there at its zoom, the next frames the unit, and so in turn.
// A selection that is not the unit first taken starts again.
class IdleFocus {
public:
	enum class Look { None, Move, Frame };
	Look Press(int unit) {
		if (step == 0) {
			held = {unit};
			step = 1;
			return Look::None;
		}
		const bool move = step == 1;
		step = move ? 2 : 1;
		return move ? Look::Move : Look::Frame;
	}
	void Selected(const std::vector<int>& now) {
		if (now == held) return;             // it holds one unit or none
		held.clear();
		step = 0;
	}
private:
	std::vector<int> held;
	int step = 0;
};

} // namespace KT1::Core::HudQuick
