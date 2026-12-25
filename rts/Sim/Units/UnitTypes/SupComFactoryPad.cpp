/* supcom, see SupComFactoryPad.h */

#include "SupComFactoryPad.h"

#include <vector>

#include "Factory.h"
#include "Game/KT1/Core/Placement/PlacementRules.h"
#include "Map/ReadMap.h"
#include "Sim/Misc/GroundBlockingObjectMap.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/SpringMath.h"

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
