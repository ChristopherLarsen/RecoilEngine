/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core: ground units flown to a shore no way reaches (AI-019).

#include <algorithm>
#include <cmath>

#include "Game/KT1/Core/AI/AiBrain.h"

namespace KT1::Core::AI {

namespace {
constexpr int RINGS = 12, RING_STEP = 8, RING_MAX = 160;   // DESIGN: the Lua's search round a landing point
constexpr float PI = 3.14159265358979323846f;            // DESIGN: math.pi
constexpr float UNLOAD_RADIUS = 64;                        // DESIGN: the Lua's
float Sq(float v) { return v * v; }
} // namespace

// the standoff point when every unit of the load can stand there, else the nearest such point on rings round it
Point2 Brain::LandingPoint(const std::vector<int>& loads, float lx, float lz) {
	std::set<int> kinds;
	for (const int u : loads)
		if (Valid(u)) kinds.insert(world.DefOf(u));
	const std::vector<int> defs(kinds.begin(), kinds.end());
	const LandKey key{defs, static_cast<int>(std::floor(lx)), static_cast<int>(std::floor(lz))};
	const auto held = state.landing.find(key);
	if (held != state.landing.end()) return held->second;
	const auto Stands = [&](float x, float z) {
		const Vec p{x, world.Height(x, z), z};
		return std::all_of(defs.begin(), defs.end(), [&](int d) { return world.CanStand(d, p); });
	};
	const auto Search = [&]() -> Point2 {
		if (Stands(lx, lz)) return {lx, lz};
		for (int r = RING_STEP; r <= RING_MAX; r += RING_STEP) {
			for (int k = 0; k < RINGS; ++k) {
				const float a = 2 * PI * static_cast<float>(k) / static_cast<float>(RINGS);   // DESIGN: the Lua's
				const float x = lx + world.Cos(a) * static_cast<float>(r) * MU, z = lz + world.Sin(a) * static_cast<float>(r) * MU;
				if (Stands(x, z)) return {x, z};
			}
		}
		return {lx, lz};
	};
	const Point2 out = Search();
	state.landing[key] = out;
	return out;
}

// the fleet escorts only where there is one: an army without a shipyard and with too few ships for a fleet does not wait for it
bool Brain::FleetFirst(const Team& t) {
	if (!t.hasWater || t.fleetOut) return false;
	const Counts c = Count(t.team);
	return c[Kind::FacNav] > 0 || (c[Kind::Naval] > 0 && static_cast<float>(c[Kind::Naval]) >= A.joint_naval_min);
}

void Brain::Carry(Team& t, const std::vector<int>& ground, float tx, float tz) {
	std::vector<int> able;
	for (const int u : ground)
		if (t.noCarry.count(world.DefOf(u)) == 0 && !DefOf(u).cantBeTransported) able.push_back(u);
	if (FleetFirst(t) || static_cast<float>(able.size()) < A.carry_min) return;   // the fleet escorts only where there is one
	std::vector<int> trans;
	for (const int u : world.TeamUnits(t.team))
		if (KindOf(u) == Kind::Trans && !world.BeingBuilt(u) && world.CommandCount(u) <= 0 && !t.carryBusy.contains(u)) trans.push_back(u);
	if (trans.empty()) return;
	std::sort(trans.begin(), trans.end());
	const Point2 l = Toward(tx, tz, t.sx, t.sz, A.carry_standoff * MU);
	std::vector<std::pair<int, std::vector<int>>> plans;
	for (const int tr : trans) {
		if (able.empty()) break;
		std::vector<int> taken, left;
		world.SelectLoad(tr, able, taken, left);
		if (!taken.empty()) plans.emplace_back(tr, taken);
		able = left;
	}
	for (const auto& [tr, loads] : plans) CarryOne(t, tr, loads, l.x, l.z, tx, tz);
}

void Brain::CarryOne(Team& t, int transport, const std::vector<int>& loads, float lx0, float lz0, float tx, float tz) {
	const Point2 l = LandingPoint(loads, lx0, lz0);
	const float ly = world.Height(l.x, l.z);
	t.carryBusy.insert(transport);
	std::string trace;
	std::vector<int> took;
	for (size_t i = 0; i < loads.size(); ++i) {
		const int u = loads[i];
		const int before = i == 0 ? 0 : std::max(world.CommandCount(transport), 0);
		const bool ok = world.Give(transport, CMD_LOAD_UNITS, {static_cast<float>(u)}, i == 0 ? 0 : OPT_SHIFT);
		const int after = world.CommandCount(transport);
		trace += Format("%sload:%s/%d", trace.empty() ? "" : ",", ok ? "true" : "false", after);
		if (after > before) {   // the order stands in the queue
			took.push_back(u);
			t.pool.erase(u);
			t.carried[u] = {l.x, l.z, tx, tz, transport, Frame(), NEVER};
		} else {                // refused at once: this kind is not planned again
			t.noCarry.insert(world.DefOf(u));
			Emit(Make("carry_refused", t.team).N("unit", u).S("udef", NameOf(u)).S("tdef", NameOf(transport)));
		}
	}
	if (took.empty()) {
		t.carryBusy.erase(transport);
		return;
	}
	const bool ok = world.Give(transport, CMD_UNLOAD_UNITS, {l.x, ly, l.z, UNLOAD_RADIUS}, OPT_SHIFT);
	trace += Format(",unload:%s/%d", ok ? "true" : "false", world.CommandCount(transport));
	std::string names;
	for (const int u : took) names += (names.empty() ? "" : ",") + std::to_string(u) + "/" + NameOf(u);
	Emit(Make("carry", t.team).N("transport", transport).S("tdef", NameOf(transport)).N("size", static_cast<int>(took.size()))
		.N("x", l.x).N("z", l.z).N("ncmd", world.CommandCount(transport)).S("trace", trace).S("loads", names));
}

void Brain::LandedOne(Team& t, int u) {
	const Carried c = t.carried[u];
	if (!Alive(u) || world.TeamOf(u) != t.team) {
		t.carried.erase(u);
		return;
	}
	const float f = Frame();
	const int in = world.Transporter(u);
	if (in != NONE) {   // aboard a transport that stands with no order left: told again to set it down
		if (world.TeamOf(in) != t.team || world.CommandCount(in) > 0 || f - (c.again != NEVER ? c.again : c.from) < F(3)) return;   // DESIGN: the Lua's 3 s
		t.carried[u].again = f;
		world.Give(in, CMD_UNLOAD_UNITS, {c.x, world.Height(c.x, c.z), c.z, UNLOAD_RADIUS}, 0);
		Emit(Make("unload_again", t.team).N("unit", u).N("transport", in));
		return;
	}
	const Vec p = world.Position(u);
	if (Sq(p.x - c.x) + Sq(p.z - c.z) < Sq(25 * MU)) {   // DESIGN: the Lua's 25 map units
		Fight(u, c.tx, 0, c.tz);
		Emit(Make("landed", t.team).N("unit", u));
		t.carried.erase(u);
		t.landedUnits[u] = f;
		return;
	}
	const int tr = c.transport;   // neither aboard nor landed: back to the pool once its carrier is gone or done
	const bool gone = !Alive(tr) || world.TeamOf(tr) != t.team;
	if (!gone && world.CommandCount(tr) > 0) return;
	t.carried.erase(u);
	t.pool.insert(u);
	float dist = -1;
	if (!gone) {
		const Vec q = world.Position(tr);
		dist = std::floor(std::sqrt(Sq(p.x - q.x) + Sq(p.z - q.z)));
	}
	Emit(Make("released", t.team).N("unit", u).B("carrier_gone", gone).S("udef", NameOf(u)).S("why", world.Dropped(u)).N("dist", dist)
		.N("age", f - c.from));
}

void Brain::Landed(Team& t) {
	std::vector<int> ids;
	for (const auto& [u, c] : t.carried) ids.push_back(u);
	for (const int u : ids)
		if (t.carried.count(u) != 0) LandedOne(t, u);
	// One slow ferry must not keep all the other transports reserved.
	t.carryBusy.clear();
	for (const auto& [u, c] : t.carried)
		if (Alive(c.transport) && world.TeamOf(c.transport) == t.team) t.carryBusy.insert(c.transport);
	ids = Keys(t.landedUnits);
	const float f = Frame();
	for (const int u : ids) {   // a landed unit with no order goes on to the enemy's nearest known structure
		if (!Alive(u) || world.TeamOf(u) != t.team) {
			t.landedUnits.erase(u);
		} else if (f - t.landedUnits[u] >= F(5) && world.CommandCount(u) <= 0) {   // DESIGN: the Lua's 5 s
			const Target to = EnemyTarget(t, "");
			Fight(u, to.x, 0, to.z);
			t.landedUnits[u] = f;
			Emit(Make("landed_on", t.team).N("unit", u).N("x", std::floor(to.x)).N("z", std::floor(to.z)));
		}
	}
}

} // namespace KT1::Core::AI
