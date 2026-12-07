/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Formations core: the hold of LuaRules/Gadgets/frm_formations.lua (FormationHold.h). No engine include.

#include "FormationHold.h"

#include <cmath>

namespace KT1::Core::Formations {

namespace {

constexpr Num REWRITE_MU = 4;                            // DESIGN (frm_formations.lua REWRITE, 2026-10-27): 4 map units
constexpr Num LAG_DEAD = 3;                              // DESIGN (FRM-001 v7 R10, frm_formations.lua LAG_DEAD): map units
constexpr Num LAG_GAIN = static_cast<Num>(5) / 100;      // DESIGN (LAG_GAIN 0.05): speed gain per map unit over the dead band
constexpr Num LAG_MAX = static_cast<Num>(115) / 100;     // DESIGN (LAG_MAX 1.15): largest factor over the slowest
constexpr Num ON_SLOT_MU = 1;                            // DESIGN (2026-11-12, ON_SLOT 1.0 * MU)
constexpr Num STOPPED_SQ = static_cast<Num>(1e-4);       // DESIGN (frm_formations.lua `vx * vx + vz * vz < 1e-4`)
constexpr int32_t MAX_RETRIES = 10;                      // DESIGN (frm_formations.lua `< 10`)
constexpr Num WAYPOINT_MU = 4;                           // DESIGN (frm_formations.lua `off <= 4 * MU`)
constexpr Num BACK_MU = 3;                               // DESIGN (frm_formations.lua `3 * MU` in front or behind)
constexpr int32_t SETTLE_S = 10;                         // DESIGN (frm_formations.lua `10 * FPS`)
constexpr Num COB_FULL_TURN = 65536;                     // PARITY:engine COB angle units per turn (frm_formations.lua)
constexpr Num PI = static_cast<Num>(3.14159265358979323846);   // PARITY:Lua math.pi as the float LUA_NUMBER
constexpr Num TWO = 2;   // DESIGN: halving (a midpoint), as frm_formations.lua

Num LuaMin(Num a, Num b) { return (b < a) ? b : a; }
Num LuaMax(Num a, Num b) { return (b > a) ? b : a; }

} // namespace

void RouteDirection(std::span<const Member> members, Num x, Num z, Num& dx, Num& dz) {
	Num cx = 0, cz = 0;
	const Num n = static_cast<Num>(members.size());
	for (const Member& m: members) {
		cx = cx + m.x / n;
		cz = cz + m.z / n;
	}
	const Num rl = std::sqrt((x - cx) * (x - cx) + (z - cz) * (z - cz));
	dx = rl > 1 ? (x - cx) / rl : 0;
	dz = rl > 1 ? (z - cz) / rl : 0;
}

bool CapOnMove(bool travel, int32_t slots, bool fly, Num slowest, Num speed) {
	return travel && slots > 1 && !fly && slowest < speed;
}

bool OrderEndsHold(bool ends, bool positional, Num px, Num pz, const HoldRecord& m, Num mu, bool player) {
	if (!ends) return false;
	const Num rewrite = REWRITE_MU * mu;
	const bool far = positional && (px - m.x) * (px - m.x) + (pz - m.z) * (pz - m.z) > rewrite * rewrite;
	return far || player;   // Reference 2026-11-10 item 2: any player order ends it
}

Num Lag(const HoldRecord& m, Num ux, Num uz, Num dx, Num dz, Num mu) {
	return ((m.x - ux) * dx + (m.z - uz) * dz) / mu;
}

Num LagWant(Num lag, Num sum, int32_t n, Num slowest, Num ownSpeed) {
	const Num excess = lag - sum / static_cast<Num>(n);
	if (!(excess > LAG_DEAD)) return slowest;
	return LuaMin(ownSpeed, slowest * LuaMin(LAG_MAX, 1 + LAG_GAIN * (excess - LAG_DEAD)));
}

Num OffSlot(const HoldRecord& m, Num ux, Num uz) {
	return std::sqrt((ux - m.x) * (ux - m.x) + (uz - m.z) * (uz - m.z));
}

bool OnSlot(Num off, Num mu) { return !(off > ON_SLOT_MU * mu); }

bool Stopped(Num vx, Num vz) { return vx * vx + vz * vz < STOPPED_SQ; }

RestStep AtRest(const HoldRecord& m, bool none, bool stopped, Num off, Num mu, bool hasQueue, bool firstIsOwn) {
	if (none && stopped && !OnSlot(off, mu) && m.retries < MAX_RETRIES) return RestStep::Retry;
	if (none && stopped) return RestStep::Turn;
	if (!m.queued && hasQueue && !firstIsOwn) return RestStep::OtherOrder;
	return RestStep::None;
}

bool RetryDue(HoldRecord& m, int32_t f, int32_t fps) {
	if (f < m.retryAt) return false;
	m.retries = m.retries + 1;
	m.retryAt = f + fps;   // DESIGN: at most once a second
	return true;
}

bool RetryByWaypoint(Num off, Num mu) { return off <= WAYPOINT_MU * mu; }

void BackPoint(const HoldRecord& m, Num mu, Num& bx, Num& bz) {
	const Num side = m.front ? 1 : -1;
	bx = m.x + side * m.fx * BACK_MU * mu;
	bz = m.z + side * m.fz * BACK_MU * mu;
}

Num TurnStep(Num want, Num have, Num turnRate) {
	const Num diff = DetMath::Mod(want - have + PI, TWO * PI) - PI;
	const Num step = LuaMax(1, turnRate) * TWO * PI / COB_FULL_TURN;   // radians per frame
	if (std::fabs(diff) <= step) return want;
	return have + (diff > 0 ? step : -step);
}

bool SettleEnds(HoldRecord& m, int32_t f, int32_t fps) {
	if (!m.settledSet) {
		m.settledSet = true;
		m.settled = f;
	}
	return f - m.settled > SETTLE_S * fps;
}

} // namespace KT1::Core::Formations
