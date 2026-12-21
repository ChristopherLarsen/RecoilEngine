/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles: see HitLand.h.

#include "HitLand.h"

#include "Game/KT1/Core/Projectiles/HitBox.h"
#include "Game/KT1/Core/SubDive/LayerTarget.h"
#include "Rendering/Models/3DModel.hpp"
#include "Sim/Misc/CategoryHandler.h"
#include "Sim/Misc/CollisionVolume.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"

namespace KT1::HitLand {

namespace {

void Apply(CUnit* unit, Core::Projectiles::LandShape shape) {
	using namespace Core::Projectiles;
	if (shape == LandShape::Keep || unit == nullptr || unit->unitDef == nullptr || unit->model == nullptr) return;

	const UnitDef* def = unit->unitDef;
	const auto it = def->customParams.find("hit_land");
	float scales[3], mid[3];
	if (it == def->customParams.end() || !ParseHitLand(it->second, scales, mid)) return;

	float3 m;
	if (shape == LandShape::Box) {
		// PARITY: AirUnit OnMotionVertEventChange, new state Bottom: RevertCollisionShape to the blueprint box; a unit
		// being built has that box too, its sphere is set only in OnStopBeingBuilt
		unit->collisionVolume.InitBox(float3(scales[0], scales[1], scales[2]));
		m = float3(mid[0], mid[1], mid[2]);
	} else {
		// PARITY: old state Bottom, or Unit OnStopBeingBuilt: SetCollisionShape('Sphere', ...); the def volume, set up as
		// CUnit::PreInit does
		unit->collisionVolume = def->collisionVolume;
		unit->collisionVolume.InitDefault(float4(unit->model->radius, unit->model->height, unit->xsize * SQUARE_SIZE, unit->zsize * SQUARE_SIZE));
		m = HitMid(unit->model->relMidPos, def->customParams);
	}
	if (unit->IsInVoid())
		unit->collisionVolume.SetIgnoreHits(true);

	// refile the unit: the new volume and mid point change the quads it reaches (HIT-QUAD)
	quadField.RemoveUnit(unit);
	unit->SetMidAndAimPos(m, m, true);
	quadField.MovedUnit(unit);
}

} // namespace

void OnAircraftState(CUnit* unit, bool wasLanded, bool landed) {
	Apply(unit, Core::Projectiles::LandSwitch(wasLanded, landed));
	SyncAirCategory(unit, landed);
}

void SyncAirCategory(CUnit* unit, bool landed) {
	if (unit == nullptr || unit->unitDef == nullptr || !unit->unitDef->canfly) return;
	CCategoryHandler* categories = CCategoryHandler::Instance();
	unit->category = Core::SubDive::AirLayerCategory(unit->category, unit->unitDef->category,
		categories->GetCategory("air"), categories->GetCategory("surface"), landed);
}

void OnBuildState(CUnit* unit, bool wasBeingBuilt, bool beingBuilt) {
	Apply(unit, Core::Projectiles::BuildSwitch(wasBeingBuilt, beingBuilt));
}

} // namespace KT1::HitLand
