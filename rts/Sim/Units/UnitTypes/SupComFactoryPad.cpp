/* supcom, see SupComFactoryPad.h */

#include "SupComFactoryPad.h"

#include <vector>

#include "Factory.h"
#include "Game/KT1/Core/Placement/Berth.h"
#include "Game/KT1/Core/Placement/PlacementRules.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Map/ReadMap.h"
#include "Rendering/Models/3DModel.hpp"
#include "Sim/Misc/GroundBlockingObjectMap.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/SpringMath.h"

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
	const auto side = KT1::DefParams::Num(*factory->unitDef, "eco_berth_x");
	if (!side.has_value())
		return ZeroVector;

	const S3DModel* dock = factory->model;
	const S3DModel* hull = (buildeeDef != nullptr)? buildeeDef->LoadModel(): nullptr;
	const float edge = (dock == nullptr)? 0.0f: std::max(0.0f, (*side < 0.0f)? -dock->mins.x: dock->maxs.x);
	const float beam = (hull == nullptr)? 0.0f: std::max(std::fabs(hull->mins.x), std::fabs(hull->maxs.x)); // it may lie either way round
	const float ahead = KT1::DefParams::Num(*factory->unitDef, "eco_berth_z").value_or(0.0f);

	const auto o = KT1::Core::Placement::TurnBerth(KT1::Core::Placement::BerthSide(*side, edge, beam), ahead, factory->buildFacing);
	return {o.x, 0.0f, o.z};
}

bool SupComFactoryPad::Inside(const CUnit* factory, const CUnit* unit)
{
	float hx = factory->xsize * (SQUARE_SIZE >> 1), hz = factory->zsize * (SQUARE_SIZE >> 1);
	if (unit->moveDef != nullptr && KT1::DefParams::Has(*factory->unitDef, "eco_berth_x")) {
		hx += unit->moveDef->xsizeh * SQUARE_SIZE;
		hz += unit->moveDef->zsizeh * SQUARE_SIZE;
	}
	return math::fabs(unit->pos.x - factory->pos.x) < hx && math::fabs(unit->pos.z - factory->pos.z) < hz;
}
