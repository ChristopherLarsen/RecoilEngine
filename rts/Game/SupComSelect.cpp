/* supcom (SEL-004-H, SEL-002 R3), see SupComSelect.h */

#include "SupComSelect.h"

#include "Game/KT1/Core/HudSelect/Select.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"

bool SupComSelect::CarriedSelectable(const CUnit* unit)
{
	return (unit != nullptr && unit->GetTransporter() != nullptr && unit->unitDef->selectable);
}

bool SupComSelect::UnfinishedHidden(const CUnit* unit)
{
	if (!unit->beingBuilt)
		return false;
	const auto& params = unit->unitDef->customParams;
	const auto queues = params.find("ord_queue_unbuilt");
	return !KT1::Core::HudSelect::UnfinishedSelectable(unit->unitDef->IsFactoryUnit(), params.find("spc_drones") != params.end(),
		queues != params.end() && queues->second == "1");
}

void SupComSelect::AfterAttach(CUnit* unit)
{
	if (unit != nullptr && unit->GetTransporter() != nullptr)
		unit->noSelect = !unit->unitDef->selectable;
}
