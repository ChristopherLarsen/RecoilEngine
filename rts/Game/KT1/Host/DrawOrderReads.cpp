/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: DrawOrderReads.h.

#include "DrawOrderReads.h"

#include "Game/UI/GuiHandler.h"
#include "Sim/Units/CommandAI/CommandDescription.h"

#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/Path/IPathManager.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1::DrawOrderReads {

void TeamUnitsOfDef(int team, int defId, std::vector<int>& out) {
	out.clear();
	if (!teamHandler.IsValidTeam(team)) return;
	for (const CUnit* u : unitHandler.GetUnitsByTeam(team))
		if (u->unitDef != nullptr && u->unitDef->id == defId) out.push_back(u->id);
}

int ActiveCommandId() {
	if (guihandler == nullptr) return 0;
	const int in = guihandler->inCommand;
	if (in < 0 || in >= static_cast<int>(guihandler->commands.size())) return 0;
	return guihandler->commands[in].id;
}

bool PlanRoute(int defId, const float3& from, const float3& to, float radius, std::vector<float3>& out) {
	out.clear();
	const UnitDef* def = unitDefHandler->GetUnitDefByID(defId);
	if (def == nullptr || pathManager == nullptr || def->pathType == -1u) return false;
	const MoveDef* moveDef = moveDefHandler.GetMoveDefByPathType(def->pathType);
	if (moveDef == nullptr) return false;
	const unsigned int id = pathManager->RequestPath(nullptr, moveDef, from, to, radius, false, true);   // unsynced, as LuaUI asks
	if (id == 0) return false;
	std::vector<int> starts;
	pathManager->GetPathWayPoints(id, out, starts);
	pathManager->DeletePath(id);
	return !out.empty();
}

} // namespace KT1::DrawOrderReads
