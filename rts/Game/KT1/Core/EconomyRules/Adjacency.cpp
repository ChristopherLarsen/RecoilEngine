/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core: adjacency bonuses (Adjacency.h). Sums run over the neighbours in ascending unit id, in float,
// in the Lua's order.

#include "Adjacency.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::EconomyRules::Adjacency {

namespace {

constexpr float EPS = 1e-6f;         // DESIGN (gamedata/eco_adjacency.lua)
constexpr float MAP_UNIT = 8;        // REQ OUT-0001: elmos per map unit
constexpr float REACH_PAD = 2 * 8;   // DESIGN (eco_adjacency.lua RefreshNear): how much further than the gap is looked

bool Gave(const Gives& g) {
	return g.energy.Any() || g.mass.Any() || g.upkeep.Any() || g.buildEnergy.Any() || g.buildMass.Any() || g.reload.Any();
}

} // namespace

int SizeClass(const DefInput& d) {
	return std::clamp(static_cast<int>(std::lround((d.width + d.depth) / 4)) - 1, 0, SIZES - 1);   // DESIGN (2026-12-11): a class per 4 of width + depth
}

bool Touching(const Structure& a, const Structure& b, float gap) {
	const float dx = std::fabs(a.x - b.x) - (a.hx + b.hx);      // negative: the footprints overlap in x
	const float dz = std::fabs(a.z - b.z) - (a.hz + b.hz);
	if (dx >= -EPS && dx <= gap + EPS && dz < -EPS) return true;
	if (dz >= -EPS && dz <= gap + EPS && dx < -EPS) return true;
	return false;
}

// where two giver defs share a code, the higher def id's values stand (the Lua's hash order: correction note C-ECO-R4)
void Adjacency::Reset(const std::vector<DefInput>& inputs) {
	structures.clear();
	defs.assign(inputs.size(), Def{});
	std::vector<std::string> codes;
	values.clear();
	any = false;
	for (size_t i = 0; i < inputs.size(); ++i) {
		Def& d = defs[i];
		d.in = inputs[i];
		const bool gives = Gave(d.in.gives);
		d.relevant = gives || d.in.productionEnergy > 0 || d.in.productionMass > 0 || d.in.upkeepEnergy > 0 || d.in.builds || d.in.armed;
		if (!d.relevant) continue;
		const auto it = std::find(codes.begin(), codes.end(), d.in.code);
		d.code = static_cast<int>(it - codes.begin());
		if (it == codes.end()) {
			codes.push_back(d.in.code);
			values.emplace_back();
		}
		if (!gives) continue;
		values[d.code] = d.in.gives;
		any = true;
	}
}

bool Adjacency::Relevant(int def) const {
	return def >= 0 && static_cast<size_t>(def) < defs.size() && defs[def].relevant;
}

bool Adjacency::Place(UnitId unit, int def, int team, float x, float z, Structure& out) {
	if (!any || !Relevant(def)) return false;
	const DefInput& in = defs[def].in;
	out = {unit, def, team, x / MAP_UNIT, z / MAP_UNIT, in.width / 2, in.depth / 2};   // DESIGN: half extents
	structures[unit] = out;
	return true;
}

bool Adjacency::Close(const Structure& n, const Structure& s, float gap) const {
	const float reach = gap + REACH_PAD;
	return std::fabs(n.x - s.x) <= n.hx + s.hx + reach && std::fabs(n.z - s.z) <= n.hz + s.hz + reach;
}

Factors Adjacency::Bonus(const Structure& s, float gap) const {
	const DefInput& mine = defs[s.def].in;
	const bool makesEnergy = mine.productionEnergy > 0;
	const bool makesMass = mine.productionMass > 0;
	const int c = SizeClass(mine);
	float e = 0;
	float m = 0;
	float u = 0;
	float be = 0;
	float bm = 0;
	float r = 0;
	for (const auto& [unit, n] : structures) {
		if (unit == s.unit) continue;
		const std::optional<Gives>& v = values[defs[n.def].code];
		if (!v || n.team != s.team || !Touching(s, n, gap)) continue;
		if (makesEnergy && mine.getsEnergy) e = e + v->energy.v[c];
		if (makesMass && mine.getsMass) m = m + v->mass.v[c];
		if (mine.upkeepEnergy > 0) u = u + v->upkeep.v[c];
		if (mine.builds) { be = be + v->buildEnergy.v[c]; bm = bm + v->buildMass.v[c]; }
		if (mine.armed) r = r + v->reload.v[c];
	}
	const auto off = [](float x) { return std::max(0.0f, 1 - x); };
	return {1 + e, 1 + m, off(u), off(be), off(bm), off(r)};
}

} // namespace KT1::Core::EconomyRules::Adjacency
