/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript core: parts that go with the way a unit moves: wheels on any ground unit, a second ship propeller, the blades on a
// tilting nacelle, the legs and doors of a landing gear, engine pods, flaps, fins, guns that only follow another, and dishes. No engine include.

#ifndef KT1_CORE_UNITSCRIPT_MOVINGPARTS_H
#define KT1_CORE_UNITSCRIPT_MOVINGPARTS_H

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

#include "Game/KT1/Core/UnitAnim/UnitAnimState.h"
#include "Game/KT1/Core/UnitScript/Crawler.h"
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

// the entries "<a>:<b>:..." of a comma list that have exactly N parts, none of them empty
template<size_t N>
std::vector<std::array<std::string, N>> Entries(const std::string& field) {
	std::vector<std::array<std::string, N>> out;
	for (size_t at = 0; at < field.size();) {
		const size_t end = std::min(field.find(',', at), field.size());
		std::array<std::string, N> part;
		size_t k = 0;
		for (size_t i = at; i < end && k < N; ++i) {
			if (field[i] == ':') ++k;
			else part[k].push_back(field[i]);
		}
		if (k == N - 1 && std::none_of(part.begin(), part.end(), [](const std::string& p) { return p.empty(); })) out.push_back(std::move(part));
		at = end + 1;
	}
	return out;
}

// pods=<piece>:<axis>:<hover>:<forward>,...: engine pods, in degrees. They point down to hover, land and stand, and swing into forward
// flight with the speed. The pose is a pure function of the flight, so a save needs nothing for it.
constexpr float POD_RATE = 75.0f;   // DESIGN: degrees a second
inline float PodShare(bool flying, float forward, float vmax) {
	constexpr float FROM = 0.1f, OVER = 0.4f;   // DESIGN: shares of the top speed: where the swing begins, and how much more ends it
	return flying && vmax > 0 ? std::clamp((forward / vmax - FROM) / OVER, 0.0f, 1.0f) : 0.0f;
}

// flaps=<piece>:<x>:<y>:<z>,...: control surfaces, each with the direction of its hinge on the port side (the starboard ones mirror it).
// A positive turn lifts the trailing edge.
struct Flap {
	std::string name;
	float axis[3] = {1, 0, 0};
};

inline std::vector<Flap> ReadFlaps(const std::string& field) {
	std::vector<Flap> out;
	for (const auto& e : Entries<4>(field)) {
		Flap f{e[0]};
		if (ToNumber(e[1], f.axis[0]) && ToNumber(e[2], f.axis[1]) && ToNumber(e[3], f.axis[2])) out.push_back(std::move(f));
	}
	return out;
}

constexpr float FLAP_RATE = 60.0f;   // DESIGN: degrees a second
// degrees: both trailing edges up in a climb, the inner side's up and the outer one's down in a turn. port: +1, starboard -1; turn:
// radians a second, positive to port; climb: the rise over the top speed
inline float FlapDegrees(bool flying, float port, float turn, float climb) {
	constexpr float MOST = 18, TURN = 12, CLIMB = 40;   // DESIGN: degrees, per radian a second, per whole top speed
	return flying ? std::clamp(CLIMB * climb + TURN * turn * port, -MOST, MOST) : 0.0f;
}

// fins=<piece>:<x>:<y>:<degrees>,...: the joints of a swimming hull's side fins, each side from the hull outward. x and y: the joint from the
// piece's own pivot, in the model file's measure, as the models have every pivot on the middle line. The beat runs outward, both sides
// together, and grows with the way the hull makes; standing still the fins are at rest. A pure function of the unit's clock and speed.
struct Fin {
	std::string name;
	float x = 0, y = 0, degrees = 0;
};

inline std::vector<Fin> ReadFins(const std::string& field) {
	std::vector<Fin> out;
	for (const auto& e : Entries<4>(field)) {
		Fin f{e[0]};
		if (ToNumber(e[1], f.x) && ToNumber(e[2], f.y) && ToNumber(e[3], f.degrees)) out.push_back(std::move(f));
	}
	return out;
}

struct FinPose { float turn = 0, dx = 0, dy = 0; };   // radians about z; what keeps the joint in its place
// order: 0 at the hull; radians: the most it turns; forward over vmax: the share of the top speed
template<class Trig>
FinPose FinAt(const Trig& trig, float x, float y, float radians, int order, float clock, float forward, float vmax) {
	constexpr float BEAT = 3.1f, LAG = 0.7f, FULL = 0.6f, STILL = 0.05f;   // DESIGN: radians a second, radians a joint, shares of the top speed
	const float share = vmax > 0 ? std::abs(forward) / vmax : 0.0f;
	if (share < STILL) return {};
	const float side = x >= 0 ? 1.0f : -1.0f;
	const float a = side * radians * std::min(1.0f, share / FULL) * trig.sin(clock * BEAT - LAG * static_cast<float>(order));
	const float c = trig.cos(a), s = trig.sin(a);
	return {a, x - (x * c - y * s), y - (x * s + y * c)};
}

// follow=<piece>:<yaw piece>:<pitch piece>,...: a gun that goes where another one points; "-" for a turn it does not have
struct Follow {
	std::string name, yaw, pitch;
};

inline std::vector<Follow> ReadFollows(const std::string& field) {
	std::vector<Follow> out;
	for (const auto& e : Entries<3>(field)) out.push_back({e[0], e[1] == "-" ? "" : e[1], e[2] == "-" ? "" : e[2]});
	return out;
}

// Where a sensor head turns to as its mast dies: the nearest half turn, and the speed that gets it there in time (radians, a second).
struct HeadTurn { float to = 0.0f, speed = 0.0f; };
inline HeadTurn HeadHome(float now) {
	constexpr float HALF = 3.14159265f, SECONDS = 0.6f;   // DESIGN: half a turn; the masts are still nearly upright then
	const float to = HALF * std::floor(now / HALF + 0.5f);
	return {to, std::abs(to - now) / SECONDS};
}

// spin_parts=<piece>:<axis>:<degrees a second>,...: pieces that turn all the time and are not called spin<n>
inline std::vector<Spinner> ReadSpinParts(const std::string& field) {
	std::vector<Spinner> out;
	for (const auto& e : Entries<3>(field)) {
		Spinner s{e[0], e[1] == "x" ? 0 : (e[1] == "y" ? 1 : 2)};
		if (ToNumber(e[2], s.dps)) out.push_back(std::move(s));
	}
	return out;
}

// pm/loco.lua CrawlerRuns: every numbered run that has all its pieces; fewer than two: none
template<class PieceOf>
std::vector<CrawlerRun> CrawlerRuns(const PieceOf& pieceOf) {
	std::vector<CrawlerRun> out;
	for (int i = 1;; ++i) {
		const std::string n = std::to_string(i);
		const CrawlerRun run{pieceOf("crawler_lower" + n), pieceOf("crawler_upper" + n), pieceOf("crawler_front" + n), pieceOf("crawler_back" + n)};
		if (run.lower < 0 || run.upper < 0 || run.front < 0 || run.back < 0) break;
		out.push_back(run);
	}
	if (out.size() < 2) out.clear();
	return out;
}

} // namespace KT1::Core::UnitScript

#endif
