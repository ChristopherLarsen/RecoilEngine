/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core: adjacency bonuses (Adjacency.h). Sums run over the neighbours in ascending unit id, in float,
// in the Lua's order.

#include "Adjacency.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace KT1::Core::EconomyRules::Adjacency {

namespace {

constexpr float EPS = 1e-6f;         // DESIGN (gamedata/eco_adjacency.lua)
constexpr float MAP_UNIT = 8;        // REQ OUT-0001: elmos per map unit
constexpr float REACH_PAD = 2 * 8;   // DESIGN (eco_adjacency.lua RefreshNear): how much further than the gap is looked

// the original gives point defences of the smallest class nothing and artillery of that class its own share
float ReloadShare(const Gives& g, const DefInput& r, int size) {
	if (!r.armed) return 0;
	return size == 0 && r.artillery ? g.reloadArtillery : g.reload.v[size];
}

} // namespace

Contribution Applicable(const Gives& g, const DefInput& r, int size) {
	if (size < 0 || size >= SIZES) return {};   // PARITY (lua.nx2 AdjacencyBuffs.lua): every buff asks for a SIZE category
	return {
		r.productionEnergy > 0 && r.getsEnergy ? g.energy.v[size] : 0.0f,
		r.productionMass > 0 && r.getsMass ? g.mass.v[size] : 0.0f,
		r.upkeepEnergy > 0 ? g.upkeep.v[size] : 0.0f,
		r.builds ? g.buildEnergy.v[size] : 0.0f,
		r.builds ? g.buildMass.v[size] : 0.0f,
		ReloadShare(g, r, size),
		r.armed ? g.weaponEnergy.v[size] : 0.0f
	};
}

// "x" for every receiver size, or "a,b,c,d,e" by size class (missing ones repeat the last)
BySize ReadSizes(const char* at) {
	BySize out;
	if (at == nullptr) return out;
	float last = 0;
	for (float& x : out.v) {
		char* end = nullptr;
		const float read = std::strtof(at, &end);
		if (end != at) {
			last = read;
			at = (*end == ',') ? end + 1 : end;
		}
		x = last;
	}
	return out;
}

bool IsArtillery(const std::string& classes, bool silo) {
	return !silo && ("," + classes + ",").find(",siege,") != std::string::npos;
}

int SizeClass(float width, float depth) {
	return std::clamp(static_cast<int>(std::lround((width + depth) / 4)) - 1, 0, SIZES - 1);   // DESIGN (2026-12-11): a class per 4 of width + depth
}

int ReadSizeClass(const char* text) {
	constexpr int STEP = 4;   // the classes' names go up by 4
	if (text == nullptr || *text == 0) return BY_FOOTPRINT;
	const int named = std::atoi(text);
	return named <= 0 ? NO_CLASS : std::clamp(named / STEP - 1, 0, SIZES - 1);
}

bool SideContact(float dx, float dz, float ax, float az, float bx, float bz, float gap) {
	const auto meets = [gap](float separation) {
		return separation >= -EPS && (separation <= EPS || separation < gap);
	};
	const float x = std::fabs(dx), z = std::fabs(dz);
	return (meets(x - ax - bx) && z <= std::fabs(az - bz) + EPS) ||
	       (meets(z - az - bz) && x <= std::fabs(ax - bx) + EPS);
}

bool Touching(const Structure& a, const Structure& b, float gap) {
	return SideContact(a.x - b.x, a.z - b.z, a.hx, a.hz, b.hx, b.hz, gap);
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
		d.relevant = d.in.Relevant();
		if (!d.relevant) continue;
		const auto it = std::find(codes.begin(), codes.end(), d.in.code);
		d.code = static_cast<int>(it - codes.begin());
		if (it == codes.end()) {
			codes.push_back(d.in.code);
			values.emplace_back();
		}
		if (!d.in.gives.Any()) continue;
		values[d.code] = d.in.gives;
		any = true;
	}
}

bool Adjacency::Relevant(int def) const {
	return def >= 0 && static_cast<size_t>(def) < defs.size() && defs[def].relevant;
}

bool Adjacency::HasGives(int def) const {
	return Relevant(def) && values[defs[def].code].has_value();
}

bool Adjacency::Place(UnitId unit, int def, int team, float x, float z, bool turned, Structure& out) {
	if (!any || !Relevant(def)) return false;
	const DefInput& in = defs[def].in;
	out = {unit, def, team, x / MAP_UNIT, z / MAP_UNIT, in.width / 2, in.depth / 2};   // DESIGN: half extents
	if (turned) std::swap(out.hx, out.hz);
	structures[unit] = out;
	return true;
}

bool Adjacency::Close(const Structure& n, const Structure& s, float gap) const {
	const float reach = gap + REACH_PAD;
	return std::fabs(n.x - s.x) <= n.hx + s.hx + reach && std::fabs(n.z - s.z) <= n.hz + s.hz + reach;
}

std::vector<std::pair<UnitId, Factors>> Adjacency::Beside(int def, float x, float z, float gap) const {
	std::vector<std::pair<UnitId, Factors>> out;
	if (!any || !Relevant(def)) return out;
	const DefInput& in = defs[def].in;
	const Structure s{NONE, def, 0, x / MAP_UNIT, z / MAP_UNIT, in.width / 2, in.depth / 2};   // DESIGN: half extents
	for (const auto& [unit, n] : structures)
		if (Close(n, s, gap)) out.emplace_back(unit, Bonus(n, gap));
	return out;
}

void Adjacency::ListGivers() {
	givers.clear();
	for (const auto& [unit, n] : structures)
		if (n.giving && values[defs[n.def].code]) givers.push_back(&n);
}

Factors Adjacency::Bonus(const Structure& s, float gap) const {
	std::vector<const Structure*> all;
	all.reserve(structures.size());
	for (const auto& [unit, n] : structures) all.push_back(&n);
	return BonusOf(s, gap, all);
}

Factors Adjacency::BonusOf(const Structure& s, float gap, const std::vector<const Structure*>& from) const {
	const DefInput& mine = defs[s.def].in;
	const int c = SizeClass(mine);
	float e = 0;
	float m = 0;
	float u = 0;
	float be = 0;
	float bm = 0;
	float r = 0;
	float w = 0;
	for (const Structure* at : from) {
		const Structure& n = *at;
		if (n.unit == s.unit) continue;
		const std::optional<Gives>& v = values[defs[n.def].code];
		if (!v || !n.giving || n.team != s.team || !Touching(s, n, gap)) continue;
		const auto add = Applicable(*v, mine, c);
		e += add.energy;
		m += add.mass;
		u += add.upkeep;
		be += add.buildEnergy;
		bm += add.buildMass;
		r += add.reload;
		w += add.weaponEnergy;
	}
	const auto off = [](float x) { return std::max(0.0f, 1 - x); };
	return {1 + e, 1 + m, off(u), off(be), off(bm), off(r), off(w)};
}

} // namespace KT1::Core::EconomyRules::Adjacency
