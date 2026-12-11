/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "SceneDraw.h"

#include "Rendering/Units/UnitDrawer.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1::SceneDraw {

bool UnitModel(int unitId) {
	const CUnit* unit = unitHandler.GetUnit(unitId);
	if (unit == nullptr || unitDrawer == nullptr) return false;
	unitDrawer->DrawIndividual(unit, true);
	return true;
}

bool Economy(int unitId, Flow& out) {
	const CUnit* unit = unitHandler.GetUnit(unitId);
	if (unit == nullptr) return false;
	out = {unit->resourcesMake.metal, unit->resourcesUse.metal, unit->resourcesMake.energy, unit->resourcesUse.energy};
	return true;
}

} // namespace KT1::SceneDraw
