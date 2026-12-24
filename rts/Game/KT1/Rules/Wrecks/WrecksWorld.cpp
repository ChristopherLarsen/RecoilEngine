/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks: what the rule reads from the engine and what it writes, each as the Spring call eco_wrecks.lua makes does
// it (rts/Lua/LuaSyncedRead.cpp, LuaSyncedCtrl.cpp). In check mode every write returns before it, after reporting what it
// would give the engine.

#include "WrecksSystem.h"

#include <algorithm>
#include <span>

#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"
#include "Game/KT1/Core/Wrecks/DeathTiming.h"
#include "Game/KT1/Core/Wrecks/WrecksReport.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/MatchEnd/MatchEndApi.h"
#include "Game/KT1/Rules/Wrecks/WrecksApi.h"
#include "Sim/Misc/TeamHandler.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureDefHandler.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/MoveTypes/SupComLayer.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Matrix44f.h"
#include "System/SpringMath.h"

namespace KT1::Wrecks {

// PARITY: a shot down aircraft is on Land or Water as it comes down (faf-re unit/CUnitMotion.cpp:2146-2160)
std::string_view LayerAtDeath(const CUnit& unit) {
	if (!unit.unitDef->canfly) return SupComLayer::Name(unit);
	if (unit.IsInAir() && !unit.IsInWater() && !unit.IsCrashing()) return "air";
	return CGround::GetHeightReal(unit.pos.x, unit.pos.z) < 0.0f ? "water" : "land";
}

// PARITY: lua/sim/units/AirUnit.lua:122-126, 146-155: an aircraft sinks where it falls into water, as any mobile unit there
bool DiesOverWater(const CUnit& unit) {
	const std::string_view layer = LayerAtDeath(unit);
	return unit.unitDef->IsImmobileUnit() ? CW::Timing::Wet(layer) : CW::Timing::Sinks(layer);
}

namespace {

constexpr int NO_TEAM = -1;                  // DESIGN (engine fact): a wreck belongs to no army
constexpr float LEAST_MAX_HEALTH = 0.1f;     // DESIGN (engine fact): Spring.SetFeatureMaxHealth's floor
constexpr float RECLAIM_TIME = 1;            // DESIGN: eco_wrecks.lua gives reclaim time 1 and all of it left
constexpr float RECLAIM_LEFT = 1;            // DESIGN
constexpr float MOST_RECLAIM_TIME = 1000000; // DESIGN (engine fact): Spring.SetFeatureResources' cap

// as Spring.SetFeatureResources(f, metal, energy, 1, 1, maxMetal, maxEnergy)
void SetResources(CFeature& f, float metal, float energy, float maxMetal, float maxEnergy) {
	f.defResources.metal = std::max(0.0f, maxMetal);                        // KT1 lint: allow direct-write callers test the mode first
	f.defResources.energy = std::max(0.0f, maxEnergy);                      // KT1 lint: allow direct-write callers test the mode first
	f.resources.metal = std::clamp(metal, 0.0f, f.defResources.metal);      // KT1 lint: allow direct-write callers test the mode first
	f.resources.energy = std::clamp(energy, 0.0f, f.defResources.energy);   // KT1 lint: allow direct-write callers test the mode first
	f.reclaimTime = std::clamp(RECLAIM_TIME, 1.0f, MOST_RECLAIM_TIME);      // KT1 lint: allow direct-write callers test the mode first
	f.reclaimLeft = std::clamp(RECLAIM_LEFT, 0.0f, 1.0f);                   // KT1 lint: allow direct-write callers test the mode first
}

// as Spring.SetFeatureRotation (pitch, yaw, roll)
void Turned(CFeature& f, const CW::Angles& angles) {
	float3 a;
	a[CMatrix44f::ANGLE_P] = angles[0];
	a[CMatrix44f::ANGLE_Y] = angles[1];
	a[CMatrix44f::ANGLE_R] = angles[2];                 // DESIGN (engine order): roll
	f.SetDirVectorsEuler(a);                            // KT1 lint: allow direct-write callers test the mode first
	f.UpdateTransform(f.pos, true);
}

auto Reporter(bool checking) {
	return [checking](const char* column, int id, int index, int count, float value) {
		Give(checking, column, id, index, count, value);
	};
}

} // namespace

const LuaWreck* EngineWorld::OfFeature(int feature) const {
	for (const LuaWreck& w : lua) {
		if (w.feature == feature) return &w;
	}
	return nullptr;
}

CW::UnitFacts EngineWorld::Unit(int unit) {
	CW::UnitFacts f;
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return f;
	f.exists = true;
	f.health = u->health;
	f.maxHealth = u->maxHealth;
	f.baseHealth = u->unitDef->health;
	f.progress = u->buildProgress;
	f.x = u->pos.x;
	f.y = u->pos.y;
	f.z = u->pos.z;
	f.heading = u->heading;
	f.airborne = u->unitDef->canfly && u->IsInAir() && !u->IsInWater();
	f.crashing = u->IsCrashing();
	f.sinks = !u->unitDef->IsImmobileUnit() && DiesOverWater(*u);
	f.wet = CW::Timing::Wet(LayerAtDeath(*u));
	return f;
}

// PARITY:02-121 only the human army's ordinary wrecks return to the playable rectangle.
std::optional<Core::OffMap::Rect> EngineWorld::ReturnBounds(int unit) {
	const CUnit* u = unitHandler.GetUnit(unit);
	if (!u || u->team == teamHandler.GaiaTeamID() || !MatchEndApi::Human(u->team)) return std::nullopt;
	const auto& b = Core::TerrainTypes::PathBounds();
	if (b.bounded) return Core::OffMap::Rect{b.x0, b.z0, b.x1, b.z1};
	return Core::OffMap::Rect{0, 0, float(mapDims.mapx * SQUARE_SIZE), float(mapDims.mapy * SQUARE_SIZE)};
}

// as UnitDefs[def].metalCost and .energyCost, read live
CW::Cost EngineWorld::UnitCost(int def) {
	const UnitDef* d = unitDefHandler->GetUnitDefByID(def);
	if (d == nullptr) return {};
	return {d->cost.metal, d->cost.energy};
}

CW::Cost EngineWorld::AddedCost(int unit) {
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return {};
	return {Doors::ParamOf(*u, "cmd_value_mass", 0), Doors::ParamOf(*u, "cmd_value_energy", 0)};
}

// check mode draws nothing: the Lua side owns the run
float EngineWorld::Random() { return checking ? CW::World::Random() : gsRNG.NextFloat(); }

CW::DeathVariants::Draw EngineWorld::DeathDraw(int unit) { return Wrecks::DeathDraw(unit, gs->GetLuaSimFrame()); }

// the ground a wreck is laid on: the heightmap plus the terrain type's height offset (05-036, as the Lua adds
// GetTerrainOffset for wreck placement); the engine's own ground is untouched
float EngineWorld::Ground(float x, float z) {
	const float height = CGround::GetHeightReal(x, z, true);
	if (readMap == nullptr) return height;
	const uint8_t* types = readMap->GetTypeMapSynced();
	if (types == nullptr) return height;
	constexpr int TYPE_CELL = SQUARE_SIZE * 2;   // DESIGN: the type map is at half resolution
	const std::span<const uint8_t> grid(types, static_cast<size_t>(mapDims.hmapx) * static_cast<size_t>(mapDims.hmapy));
	return height + Core::TerrainTypes::OffsetAt(Core::TerrainTypes::SharedTable(), grid, mapDims.hmapx, mapDims.hmapy,
		Core::TerrainTypes::PointCell(x, TYPE_CELL), Core::TerrainTypes::PointCell(z, TYPE_CELL));
}

CW::FeatureFacts EngineWorld::Feature(int feature) {
	CW::FeatureFacts out;
	const CFeature* f = featureHandler.GetFeature(feature);
	if (f == nullptr) return out;
	out.valid = true;
	out.health = f->health;
	out.maxHealth = f->maxHealth;
	out.metal = f->resources.metal;
	out.maxMetal = f->defResources.metal;
	out.energy = f->resources.energy;
	out.maxEnergy = f->defResources.energy;
	return out;
}

// as Spring.CreateFeature(def, x, y, z, heading, -1)
int EngineWorld::Make(const CW::Creation& c) {
	const FeatureDef* def = featureDefHandler->GetFeatureDefByID(c.def);
	CW::ReportCreation(c, Reporter(checking));
	if (checking) {
		for (LuaWreck& w : lua) {
			if (w.unit != c.unit || w.used) continue;
			w.used = true;
			return w.feature;
		}
		return CW::NONE;
	}
	if (def == nullptr) return CW::NONE;
	FeatureLoadParams params;
	params.parentObj = nullptr;
	params.unitDef = nullptr;
	params.featureDef = def;
	params.pos = float3(c.x, c.y, c.z);
	params.speed = ZeroVector;
	params.featureID = CW::NONE;
	params.teamID = NO_TEAM;
	params.allyTeamID = NO_TEAM;
	params.heading = static_cast<short>(c.heading);
	params.facing = GetFacingFromHeading(params.heading);
	params.wreckLevels = 0;
	params.smokeTime = 0;
	CFeature* made = featureHandler.LoadFeature(params);            // KT1 lint: allow direct-write the mode is tested above
	if (made != nullptr && c.afloat) {   // PARITY: a prop of the original does not fall or sink; the engine's feature physics would take it down
		made->moveCtrl.enabled = true;
		featureHandler.SetFeatureUpdateable(made);
	}
	return made != nullptr ? made->id : CW::NONE;
}

// REQ ECO-009 R7; wrecks stop no projectile and no ray: as Spring.SetFeatureBlocking(f, blk, blk, false, false)
void EngineWorld::Block(int feature, const CW::Creation& c) {
	const FeatureDef* def = featureDefHandler->GetFeatureDefByID(c.def);
	const bool blocking = def != nullptr && def->collidable;
	Give(checking, "block", c.unit, 0, 0, blocking ? 1.0f : 0.0f);
	if (checking) return;
	CFeature* f = featureHandler.GetFeature(feature);
	if (f == nullptr) return;
	if (blocking) f->SetCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);
	else f->ClearCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);
	if (blocking) f->Block();
	else f->UnBlock();
	f->UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_PROJECTILES, false);
	f->UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_QUADMAPRAYS, false);
}

// as Spring.GetFeatureRotation. In check mode the wreck is Lua's, already posed: what Lua read before it turned it
CW::Angles EngineWorld::Rotation(int feature) {
	if (checking) {
		const LuaWreck* w = OfFeature(feature);
		return w != nullptr ? w->read : CW::Angles{};
	}
	const CFeature* f = featureHandler.GetFeature(feature);
	if (f == nullptr) return {};
	const float3 a = f->GetTransformMatrix(true).GetEulerAnglesLftHand();
	return {a[CMatrix44f::ANGLE_P], a[CMatrix44f::ANGLE_Y], a[CMatrix44f::ANGLE_R]};
}

// as Spring.SetFeatureMoveCtrl(f, true) and Spring.SetFeatureRotation
void EngineWorld::Lay(int feature, int unit, const CW::Angles& angles) {
	for (size_t i = 0; i < angles.size(); ++i) Give(checking, "pose", unit, static_cast<int>(i), 0, angles[i]);
	if (checking) return;
	CFeature* f = featureHandler.GetFeature(feature);
	if (f == nullptr) return;
	f->moveCtrl.enabled = true;                   // the engine's own feature physics would level it
	featureHandler.SetFeatureUpdateable(f);
	Turned(*f, angles);
}

void EngineWorld::Keep(int feature, const CW::Angles& angles) {
	for (size_t i = 0; i < angles.size(); ++i) Give(checking, "pose_turn", feature, static_cast<int>(i), 0, angles[i]);
	if (checking) return;
	CFeature* f = featureHandler.GetFeature(feature);
	if (f != nullptr) Turned(*f, angles);
}

// as SetFeatureMaxHealth, SetFeatureHealth and SetFeatureResources(f, m, e, 1, 1, m, e)
void EngineWorld::Finish(int feature, const CW::Wreck& w) {
	CW::ReportFinish(w, Reporter(checking));
	if (checking) return;
	Give(false, "wreck_feature", w.unit, 0, 0, static_cast<float>(feature));
	CFeature* f = featureHandler.GetFeature(feature);
	if (f == nullptr) return;
	f->maxHealth = std::max(LEAST_MAX_HEALTH, w.health);      // KT1 lint: allow direct-write the mode is tested above
	f->health = std::min(f->health, f->maxHealth);            // KT1 lint: allow direct-write the mode is tested above
	f->health = std::min(f->maxHealth, w.health);             // KT1 lint: allow direct-write the mode is tested above
	// Persist the source on the feature itself. A model may be shared, and unit IDs are reused.
	auto& source = f->modParams[SOURCE_DEF];
	source.los = LuaRulesParams::RULESPARAMLOS_PRIVATE;
	source.value.emplace<float>(static_cast<float>(w.def));
	SetResources(*f, w.metal, w.energy, w.metal, w.energy);
}

void EngineWorld::Shrink(int feature, float metal, float energy, float maxMetal, float maxEnergy) {
	CW::ReportResources(feature, metal, energy, maxMetal, maxEnergy, Reporter(checking));
	if (checking) return;
	CFeature* f = featureHandler.GetFeature(feature);
	if (f != nullptr) SetResources(*f, metal, energy, maxMetal, maxEnergy);
}

// port 02-041
void EngineWorld::Remove(int feature) {
	if (checking) return;
	CFeature* f = featureHandler.GetFeature(feature);
	if (f != nullptr) featureHandler.DeleteFeature(f);               // KT1 lint: allow direct-write the mode is tested above
}

} // namespace KT1::Wrecks
