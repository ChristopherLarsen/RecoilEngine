/* supcom, see SupComFactoryPad.h */

#include "SupComFactoryPad.h"

#include <vector>

#include "Factory.h"
#include "Game/KT1/Core/Placement/Berth.h"
#include "Game/KT1/Core/Placement/PlacementRules.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Rules/Common/FactoryDeck.h"
#include "Game/KT1/Rules/Rally/RallyApi.h"
#include "Map/ReadMap.h"
#include "Rendering/Models/3DModel.hpp"
#include "Sim/Misc/GroundBlockingObjectMap.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/MoveTypes/MoveMath/MoveMath.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/SpringMath.h"
#include "System/Threading/ThreadPool.h"

#include <algorithm>
#include <cmath>
#include <variant>

bool SupComFactoryPad::Blocked(const CFactory* factory, const float3& buildPos)
{
	const float clear = factory->unitDef->supcomPadClear;

	if (clear < 0.0f)
		return groundBlockingObjectMap.GroundBlocked(buildPos, factory);

	const int x = int(buildPos.x / SQUARE_SIZE);
	const int z = int(buildPos.z / SQUARE_SIZE);
	if (static_cast<unsigned int>(x) >= mapDims.mapx || static_cast<unsigned int>(z) >= mapDims.mapy)
		return false;

	const CGroundBlockingObjectMap::BlockingMapCell& cell = groundBlockingObjectMap.GetCellUnsafeConst(z * mapDims.mapx + x);
	for (size_t i = 0, n = cell.size(); i < n; i++) {
		const CSolidObject* obj = cell[i];
		if (obj == factory)
			continue;
		const CUnit* u = dynamic_cast<const CUnit*>(obj);
		if (u == nullptr || u->immobile)
			return true;
		const bool leaving = u->UsingScriptMoveType() || (u->commandAI != nullptr && !u->commandAI->commandQue.empty());
		if (KT1::Core::Placement::HoldsPad(leaving, u->pos.SqDistance2D(buildPos), clear))
			return true;
	}
	return false;
}

int SupComFactoryPad::BuildSpin(const CFactory* factory)
{
	const auto it = factory->modParams.find("supcom_build_spin");
	if (it == factory->modParams.end())
		return 0;
	const float* deg = std::get_if<float>(&it->second.value);
	if (deg == nullptr || !std::isfinite(*deg))
		return 0;
	// degrees to heading units (SPRING_CIRCLE_DIVS per turn), rounded; the rules param is synced, so every client turns alike
	return int(std::lround(double(*deg) * (SPRING_CIRCLE_DIVS / 360.0)));
}

float3 SupComFactoryPad::Berth(const CFactory* factory, const UnitDef* buildeeDef)
{
	const S3DModel* dock = factory->model;
	const S3DModel* hull = (buildeeDef != nullptr)? buildeeDef->LoadModel(): nullptr;

	// a Gantry (customParams eco_tower_z, eco_tower_y): in front of its tower, or above it
	if (const auto front = KT1::DefParams::Num(*factory->unitDef, "eco_tower_z"); front.has_value()) {
		if (hull == nullptr)
			return ZeroVector;
		const float reach = std::max(std::fabs(hull->mins.z), std::fabs(hull->maxs.z)); // it may lie either way round
		const float room = factory->unitDef->zsize * (SQUARE_SIZE >> 1) - 1.0f; // the centre stays over the pad
		const float top = KT1::DefParams::Num(*factory->unitDef, "eco_tower_y").value_or(0.0f);
		const auto p = KT1::Core::Placement::ClearOfTower(*front, top, reach, room, buildeeDef->canfly);
		const auto o = KT1::Core::Placement::TurnBerth(0.0f, p.ahead, factory->buildFacing);
		return {o.x, p.lift, o.z};
	}

	const auto side = KT1::DefParams::Num(*factory->unitDef, "eco_berth_x");
	if (!side.has_value())
		return ZeroVector;

	const float edge = (dock == nullptr)? 0.0f: std::max(0.0f, (*side < 0.0f)? -dock->mins.x: dock->maxs.x);
	const float beam = (hull == nullptr)? 0.0f: std::max(std::fabs(hull->mins.x), std::fabs(hull->maxs.x)); // it may lie either way round
	const float ahead = KT1::DefParams::Num(*factory->unitDef, "eco_berth_z").value_or(0.0f);

	const auto o = KT1::Core::Placement::TurnBerth(KT1::Core::Placement::BerthSide(*side, edge, beam), ahead, factory->buildFacing);
	return {o.x, 0.0f, o.z};
}

float SupComFactoryPad::OnDeck(const CFactory* factory, const float3& buildPos)
{
	return std::max(buildPos.y, factory->pos.y + KT1::FactoryDeck(factory, nullptr).Lift(buildPos.x, buildPos.z));
}

bool SupComFactoryPad::Inside(const CUnit* factory, const CUnit* unit)
{
	float hx = factory->xsize * (SQUARE_SIZE >> 1), hz = factory->zsize * (SQUARE_SIZE >> 1);
	if (unit->moveDef != nullptr) {
		hx += unit->moveDef->xsizeh * SQUARE_SIZE;
		hz += unit->moveDef->zsizeh * SQUARE_SIZE;
	}
	return math::fabs(unit->pos.x - factory->pos.x) < hx && math::fabs(unit->pos.z - factory->pos.z) < hz;
}

void SupComFactoryPad::LetOut(CUnit* unit)
{
	if (unit->exitFactoryId >= 0 || unit->moveDef == nullptr || unit->moveDef->speedModClass == MoveDef::Ship || unit->beingBuilt || unit->GetTransporter() != nullptr)
		return;

	QuadFieldQuery q;
	q.threadOwner = ThreadPool::GetThreadNum();
	quadField.GetUnitsExact(q, unit->pos, SQUARE_SIZE * 1.0f, false);
	for (const CUnit* f: *q.units) {
		if (f == unit || !f->immobile || f->isDead || f->beingBuilt || !f->unitDef->IsFactoryUnit() || f->FloatOnWater())
			continue;
		if (!KT1::Core::Placement::StandsIn(unit->pos.x - f->pos.x, unit->pos.z - f->pos.z, f->xsize * (SQUARE_SIZE >> 1), f->zsize * (SQUARE_SIZE >> 1), SQUARE_SIZE))
			continue;
		unit->exitFactoryId = f->id;   // footprints do not overlap: there is only one
		return;
	}
}

std::optional<float3> SupComFactoryPad::WayOut(const CUnit* factory, const CUnit* unit, const float3& goal)
{
	const float hx = factory->xsize * (SQUARE_SIZE >> 1), hz = factory->zsize * (SQUARE_SIZE >> 1);
	const float3 to = goal - factory->pos;
	if (unit->moveDef == nullptr || (math::fabs(to.x) < hx && math::fabs(to.z) < hz))
		return std::nullopt;

	// a ship beside its dock (playtest bug 20): along its own berth. The exit points of the original's yards lie up to 10 elmos to the side
	// of where our hulls lie, and one that steered at them swung its stern into the dock, then turned on the spot there (L23891)
	if (KT1::DefParams::Num(*factory->unitDef, "eco_berth_x").has_value() && !unit->unitDef->canfly) {
		const float3 at = unit->pos - factory->pos;
		const auto half = [](const S3DModel* m) { return (m == nullptr)? 0.0f: std::max(std::fabs(m->mins.z), std::fabs(m->maxs.z)); };
		// out of the footprint as Inside() counts it, and the stern past the dock
		const float yard = std::max(hx, hz) + (std::max(unit->moveDef->xsizeh, unit->moveDef->zsizeh) + 2) * SQUARE_SIZE;
		const float past = std::max(yard, half(factory->model) + half(unit->model) + SQUARE_SIZE);
		const auto way = KT1::Core::Placement::BerthWay({at.x, at.z}, {unit->frontdir.x, unit->frontdir.z}, {to.x, to.z}, factory->buildFacing, past);
		if (!way.has_value())
			return std::nullopt;
		return factory->pos + float3(way->x, 0.0f, way->z);
	}

	std::vector<KT1::Core::Rally::WayOut> ways;
	KT1::Core::Rally::WaysOut(KT1::RallyApi::ExitPoints(*factory, *unit), factory->buildFacing, hx, hz, to.x, to.z, ways);

	const auto open = [&](const KT1::Core::Rally::WayOut& way) {
		MoveTypes::CheckCollisionQuery query(unit);
		// from the first square past the edge to where the unit steers
		for (float back = 0.0f; back < 16.0f; back += SQUARE_SIZE) {
			const float3 at = factory->pos + float3(way.x - way.dirX * back, 0.0f, way.z - way.dirZ * back);
			if (!at.IsInBounds())
				return false;
			const int x = int(at.x / SQUARE_SIZE), z = int(at.z / SQUARE_SIZE);
			query.UpdateElevationForPos(int2(x, z));
			if (CMoveMath::GetPosSpeedMod(*unit->moveDef, x, z) <= 0.0f || (CMoveMath::SquareIsBlocked(*unit->moveDef, x, z, &query) & CMoveMath::BLOCK_STRUCTURE) != 0)
				return false;
		}
		return true;
	};

	// the ramp ahead first: there is no room between the walls to turn round on the platform
	// PARITY: FactoryUnit.lua:306-357, the unit is turned to the roll-off point nearest the rally and moved off there before any other order
	const auto ahead = [&](const KT1::Core::Rally::WayOut& way) {
		constexpr float FACES = 0.7f; // DESIGN: within 45 degrees
		return way.dirX * unit->frontdir.x + way.dirZ * unit->frontdir.z > FACES;
	};
	std::stable_partition(ways.begin(), ways.end(), ahead);

	const auto way = std::find_if(ways.begin(), ways.end(), open);
	const auto& best = (way != ways.end())? way: ways.begin(); // walled in: over the nearest ramp all the same
	if (ways.empty() || best->straight)
		return std::nullopt;
	return factory->pos + float3(best->x, 0.0f, best->z);
}
