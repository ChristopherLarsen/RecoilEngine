/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule MatchStart: where each army starts and its start units (game_spawn.lua).
// KT1 lint: allow direct-write the gadgets' writes; the rule has no check mode
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cmath>

#include "Game/GameHelper.h"
#include "Game/KT1/Core/Lifecycle/Lifecycle.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/MatchStart/MatchStartRule.h"
#include "Game/KT1/Rules/Relations/RelationsApi.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Sim/Features/Feature.h"
#include "Sim/Misc/GlobalSynced.h"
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
	CFeature* feature = nullptr;
	if (CGameHelper::TestUnitBuildSquare(bi, feature, -1, true) <= CGameHelper::BUILDSQUARE_OCCUPIED) return false;
	return Doors::Create(d, at.x, at.y, at.z, Core::Lifecycle::DEFAULT_SPAWN_FACING, team) != nullptr;
}

} // namespace

// the factory towards the map centre, the generators in a block behind the start, the extractors on the nearest points
void MatchStart::Base(const StartArmy& army, float x, float z, const std::vector<MS::Point>& points) {
	// Prebuilt extractors reserve their deposits before any other buildings.
	struct Near { float x, z, d; };
	std::vector<Near> near;
	for (const MS::Point& p : points) near.push_back({p.x, p.z, Sq(p.x - x) + Sq(p.z - z)});
	std::sort(near.begin(), near.end(), [](const Near& a, const Near& b) {   // ties: x, then z
		if (a.d != b.d) return a.d < b.d;
		if (a.x != b.x) return a.x < b.x;
		return a.z < b.z;
	});
	size_t extractors = 0;
	for (const auto& spot : near) {
		if (Put(army.extractor, spot.x, spot.z, army.team) && ++extractors == EXTRACTORS) break;
	}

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
}

int32_t MatchStart::Spawn(const StartArmy& army, bool base, const std::vector<MS::Point>& points, const MS::Place* at) {
	const auto it = state.spawned.find(army.team);
	const UnitDef* d = army.unit >= 0 ? unitDefHandler->GetUnitDefByID(army.unit) : nullptr;
	if (it == state.spawned.end() || d == nullptr || it->second.x < 0) return Doors::NO_UNIT;
	const float x = at != nullptr ? at->x : it->second.x, z = at != nullptr ? at->z : it->second.z;
	CUnit* u = Doors::Create(d, x, CGround::GetHeightReal(x, z), z, Core::Lifecycle::DEFAULT_SPAWN_FACING, army.team);
	const float dx = MapX() / 2 - x, dz = MapZ() / 2 - z;   // DESIGN: the middle
	const float len = math::sqrt(dx * dx + dz * dz);
	if (u != nullptr && len > 0) u->ForcedSpin(float3(dx / len, 0.0f, dz / len).SafeNormalize());
	if (u != nullptr) RelationsApi::NameCommander(*u);
	if (base && u != nullptr) Base(army, x, z, points);
	return u != nullptr ? u->id : Doors::NO_UNIT;
}

} // namespace KT1
