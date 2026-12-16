/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "SceneDraw.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"

#include "Rendering/Units/UnitDrawer.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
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
	Core::Economy::UnitRates rates;
	if (KT1::Economy::ReadRates(unitId, rates)) {
		out = {rates.made.m, rates.used.m, rates.made.e, rates.used.e};
		return true;
	}
	out = {unit->resourcesMake.metal, unit->resourcesUse.metal, unit->resourcesMake.energy, unit->resourcesUse.energy};
	return true;
}

Store StoreOf(int defId) {
	const UnitDef* def = unitDefHandler->GetUnitDefByID(defId);
	if (def == nullptr || !def->IsImmobileUnit() || def->HasWeapons() || !def->buildOptions.empty()) return {};
	return {def->storage.metal > 0.0f, def->storage.energy > 0.0f};
}

} // namespace KT1::SceneDraw
