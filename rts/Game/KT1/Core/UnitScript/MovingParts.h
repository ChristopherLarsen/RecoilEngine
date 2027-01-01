/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript core: parts that go with the way a unit moves: wheels on any ground unit, a second ship propeller, the blades on a
// tilting nacelle, and the legs and doors of a landing gear. No engine include.

#ifndef KT1_CORE_UNITSCRIPT_MOVINGPARTS_H
#define KT1_CORE_UNITSCRIPT_MOVINGPARTS_H

#include <algorithm>
#include <string>
#include <vector>

#include "Game/KT1/Core/UnitAnim/UnitAnimState.h"
#include "Game/KT1/Core/UnitScript/Desc.h"

namespace KT1::Core::UnitScript {

// A positive turn about x takes the top of a wheel forward. Small wheels at full speed go round several times between two poses, and the
// shortest way to the next one could be backwards: the roll stays under a third of a turn a pose (a tenth of a second).
constexpr float WHEEL_MOST = 12.0f;   // DESIGN: radians a second

// How fast a wheel rolls, radians a second, forward positive. right: +1 for a wheel at positive x, -1 for one at negative x.
// Wheels and treads have their sides from the land cycle; on a hovering or walking unit they follow the way over the ground.
inline float WheelRate(const UnitAnim::UnitState& u, float right, float track, bool lock) {
	if (u.wr <= 0) return 0;
	float way;
	if (u.loco == UnitAnim::L_WHEELS || u.loco == UnitAnim::L_TREADS) way = (right > 0 ? u.sl : u.sr) * u.stride;
	else if (lock || !u.land) way = 0;
	else way = u.vs - right * u.turn * track;
	return std::clamp(way / u.wr, -WHEEL_MOST, WHEEL_MOST);
}

// the numbers n of the pieces "<word><n>", in order, gaps and all
template<class Names>
std::vector<int> NumberedAll(const Names& pieces, std::string_view word) {
	std::vector<int> out;
	for (const auto& [name, piece] : pieces) {
		const std::string_view n = name;
		if (n.size() <= word.size() || n.size() > word.size() + 3 || !n.starts_with(word)) continue;   // DESIGN: up to 999
		int value = 0;
		for (const char c : n.substr(word.size())) value = c >= '0' && c <= '9' && value >= 0 ? value * 10 + (c - '0') : -1;
		if (value > 0) out.push_back(value);
	}
	std::sort(out.begin(), out.end());
	return out;
}

// One leg or door of a landing gear: its turn with the gear down and with it up. The description's gear_legs=<piece>:<axis>:<down>:<up>,...
// in degrees, for a model whose gear the plain rule (gear1 and gear2 down at rest) does not fit.
struct GearLeg {
	std::string name;
	int axis = 0;
	float down = 0, up = 0;   // degrees
};

inline std::vector<GearLeg> ReadGearLegs(const std::string& field) {
	std::vector<GearLeg> out;
	for (size_t at = 0; at < field.size();) {
		const size_t end = std::min(field.find(',', at), field.size());
		std::string part[4];   // DESIGN: piece, axis, down, up
		int k = 0;
		for (size_t i = at; i < end; ++i) {
			if (field[i] == ':') { if (++k > 3) break; }
			else part[k].push_back(field[i]);
		}
		GearLeg leg{part[0], part[1] == "x" ? 0 : (part[1] == "y" ? 1 : 2)};
		if (k == 3 && !leg.name.empty() && ToNumber(part[2], leg.down) && ToNumber(part[3], leg.up)) out.push_back(leg);
		at = end + 1;
	}
	return out;
}

} // namespace KT1::Core::UnitScript

#endif
