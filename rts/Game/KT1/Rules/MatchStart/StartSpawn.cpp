/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule MatchStart: where each army starts and its start units (game_spawn.lua).
// KT1 lint: allow direct-write the gadgets' writes; the rule has no check mode
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cmath>
#include <map>

#include "Game/GameHelper.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/MatchStart/MatchStartRule.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Sim/Features/Feature.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/BuildInfo.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/SpringMath.h"

namespace KT1 {

namespace MS = Core::MatchStart;

namespace {

// DESIGN (game_spawn.lua, OUT-0010): the start base
constexpr int FACTORY_FIRST = 22, FACTORY_LAST = 60, FACTORY_STEP = 4;   // DESIGN: map units ahead
constexpr float MAP_UNIT = 8, GENERATOR_STEP = 48, GENERATOR_BEHIND = 80;   // DESIGN: elmos
constexpr int RINGS = 4, GENERATORS = 4;                                 // DESIGN: the generators and their rings
constexpr size_t EXTRACTORS = 4;                                         // DESIGN: the extractors

float Sq(float v) { return math::pow(v, 2.0f); }   // DESIGN: Lua's ^ 2
float MapX() { return static_cast<float>(mapDims.mapx * SQUARE_SIZE); }
float MapZ() { return static_cast<float>(mapDims.mapy * SQUARE_SIZE); }

bool Put(int32_t def, float x, float z, int32_t team) {
	const UnitDef* d = def >= 0 ? unitDefHandler->GetUnitDefByID(def) : nullptr;
	if (d == nullptr) return false;
	BuildInfo bi(d, float3(x, CGround::GetHeightReal(x, z), z), FACING_SOUTH);
	const float3 at = CGameHelper::Pos2BuildPos(bi, true);
	bi.pos = at;
	bi.pos = CGameHelper::Pos2BuildPos(bi, true);
	CFeature* feature = nullptr;
	if (CGameHelper::TestUnitBuildSquare(bi, feature, -1, true) == CGameHelper::BUILDSQUARE_BLOCKED) return false;
	return Doors::Create(d, at.x, at.y, at.z, FACING_SOUTH, team) != nullptr;
}

// allies together: the free spots along the line through the two farthest apart, the teams by alliance
void Balance(std::vector<MS::Place>& spots, std::vector<int32_t>& rest) {
	size_t a = 0, b = 0;
	float best = -1;
	for (size_t i = 0; i < spots.size(); ++i) {
		for (size_t j = i + 1; j < spots.size(); ++j) {
			const float d = Sq(spots[i].x - spots[j].x) + Sq(spots[i].z - spots[j].z);
			if (d <= best) continue;
			a = i;
			b = j;
			best = d;
		}
	}
	if (!spots.empty()) {
		const float ax = spots[a].x, az = spots[a].z;
		const float dx = spots[b].x - ax, dz = spots[b].z - az;
		std::sort(spots.begin(), spots.end(), [&](const MS::Place& p, const MS::Place& q) {   // ties: x, then z
			const float a1 = (p.x - ax) * dx + (p.z - az) * dz, a2 = (q.x - ax) * dx + (q.z - az) * dz;
			if (a1 != a2) return a1 < a2;
			if (p.x != q.x) return p.x < q.x;
			return p.z < q.z;
		});
	}
	std::sort(rest.begin(), rest.end(), [](int32_t p, int32_t q) {
		const int ap = teamHandler.AllyTeam(p), aq = teamHandler.AllyTeam(q);
		return ap != aq ? ap < aq : p < q;
	});
}

// PARITY:15-087 balanced_reveal_mirrored (lobby.lua, the mirrored branch): two equal teams; the k-th of the first
// team and the k-th of the second stand on mirrored spots (either end of the balance line), and the pairs are
// shuffled with one shared swap so each pair stays mirrored. DESIGN: no ratings here, so pairs go by army number.
void Mirror(std::vector<MS::Place>& spots, std::vector<int32_t>& rest) {
	if (rest.empty() || rest.size() % 2 != 0 || spots.size() < rest.size()) return;
	const size_t n = rest.size() / 2;
	const int first = teamHandler.AllyTeam(rest[0]);
	for (size_t i = 0; i < rest.size(); ++i) if ((teamHandler.AllyTeam(rest[i]) == first) != (i < n)) return;   // not two equal teams
	std::vector<MS::Place> mine(spots.begin(), spots.begin() + n), theirs;
	for (size_t k = 0; k < n; ++k) theirs.push_back(spots[spots.size() - 1 - k]);   // the mirror of mine[k]
	for (size_t i = 0; i < n; ++i) {   // one swap on both teams
		const size_t r = static_cast<size_t>(gsRNG.NextInt(static_cast<int>(n)));
		std::swap(mine[i], mine[r]);
		std::swap(theirs[i], theirs[r]);
	}
	spots.assign(mine.begin(), mine.end());
	spots.insert(spots.end(), theirs.begin(), theirs.end());
}

} // namespace

void MatchStart::Positions(const std::string& mode, const std::vector<int32_t>& chosen, const std::vector<MS::Place>& spots) {
	const std::vector<int32_t> teams = Teams();
	state.spawned.clear();
	const bool all = std::all_of(teams.begin(), teams.end(), [this](int32_t t) { return state.positions.count(t) != 0; });
	if (chosen.empty() && state.hasLayout && all) {   // the layout decides, unless the setup fixed spots
		for (const int32_t t : teams) state.spawned[t] = state.positions[t];
		return;
	}
	std::vector<char> taken(spots.size(), 0);
	for (size_t i = 0; i + 1 < chosen.size(); i += 2) {   // DESIGN: pairs
		const size_t s = static_cast<size_t>(chosen[i + 1]);
		if (s >= spots.size() || taken[s] != 0) continue;
		state.spawned[chosen[i]] = spots[s];
		taken[s] = 1;
	}
	std::vector<MS::Place> free;
	std::vector<int32_t> rest;
	for (size_t i = 0; i < spots.size(); ++i) if (taken[i] == 0) free.push_back(spots[i]);
	for (const int32_t t : teams) if (state.spawned.count(t) == 0) rest.push_back(t);
	if (mode == "random") {
		for (size_t i = free.size(); i >= 2; --i) std::swap(free[i - 1], free[gsRNG.NextInt(static_cast<int>(i))]);   // DESIGN: down to the second
	} else if (mode == "balanced" || mode == "balanced_flex") {
		Balance(free, rest);
	} else if (mode == "balanced_mirrored") {
		Balance(free, rest);
		Mirror(free, rest);
	}
	for (size_t i = 0; i < rest.size(); ++i) {
		const float3& p = teamHandler.Team(rest[i])->GetStartPos();
		state.spawned[rest[i]] = i < free.size() ? free[i] : MS::Place{p.x, p.y, p.z};
	}
}

// the factory towards the map centre, the generators in a block behind the start, the extractors on the nearest points
void MatchStart::Base(const StartArmy& army, float x, float z, const std::vector<MS::Point>& points) {
	float cx = MapX() / 2 - x, cz = MapZ() / 2 - z;   // DESIGN: the middle
	const float l = std::max(1.0f, math::sqrt(cx * cx + cz * cz));
	cx = cx / l;
	cz = cz / l;
	for (int r = FACTORY_FIRST; r <= FACTORY_LAST; r += FACTORY_STEP)
		if (Put(army.factory, x + cx * static_cast<float>(r) * MAP_UNIT, z + cz * static_cast<float>(r) * MAP_UNIT, army.team)) break;
	int made = 0;
	for (int ring = 1; ring <= RINGS; ++ring) {
		for (int i = -ring; i <= ring; ++i) {
			const int at[4][2] = {{i, -ring}, {i, ring}, {-ring, i}, {ring, i}};   // DESIGN: the ring's four sides
			for (const auto& p : at) {
				if (made >= GENERATORS) continue;
				const float gx = x - cx * GENERATOR_BEHIND + static_cast<float>(p[0]) * GENERATOR_STEP;
				const float gz = z - cz * GENERATOR_BEHIND + static_cast<float>(p[1]) * GENERATOR_STEP;
				if (Put(army.generator, gx, gz, army.team)) made = made + 1;
			}
		}
	}
	struct Near { float x, z, d; };
	std::vector<Near> near;
	for (const MS::Point& p : points) near.push_back({p.x, p.z, Sq(p.x - x) + Sq(p.z - z)});
	std::sort(near.begin(), near.end(), [](const Near& a, const Near& b) {   // ties: x, then z
		if (a.d != b.d) return a.d < b.d;
		if (a.x != b.x) return a.x < b.x;
		return a.z < b.z;
	});
	for (size_t i = 0; i < std::min(EXTRACTORS, near.size()); ++i) Put(army.extractor, near[i].x, near[i].z, army.team);
}

int32_t MatchStart::Spawn(const StartArmy& army, bool base, const std::vector<MS::Point>& points) {
	const auto it = state.spawned.find(army.team);
	const UnitDef* d = army.unit >= 0 ? unitDefHandler->GetUnitDefByID(army.unit) : nullptr;
	if (it == state.spawned.end() || d == nullptr || it->second.x < 0) return Doors::NO_UNIT;
	const float x = it->second.x, z = it->second.z;
	CUnit* u = Doors::Create(d, x, CGround::GetHeightReal(x, z), z, FACING_SOUTH, army.team);
	const float dx = MapX() / 2 - x, dz = MapZ() / 2 - z;   // DESIGN: the middle
	const float len = math::sqrt(dx * dx + dz * dz);
	if (u != nullptr && len > 0) u->ForcedSpin(float3(dx / len, 0.0f, dz / len).SafeNormalize());
	if (base) Base(army, x, z, points);
	return u != nullptr ? u->id : Doors::NO_UNIT;
}

} // namespace KT1
