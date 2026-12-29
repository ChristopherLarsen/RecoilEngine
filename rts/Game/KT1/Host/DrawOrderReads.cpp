/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: DrawOrderReads.h.

#include "DrawOrderReads.h"

#include "DrawSight.h"
#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Rules/Orders/OrdersApi.h"
#include "Game/UI/GuiHandler.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/GroundMoveType.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/MoveTypes/MoveMath/MoveMath.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/Path/IPathManager.h"
#include "Sim/Units/CommandAI/CommandDescription.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Log/ILog.h"

#include <algorithm>

namespace KT1::DrawOrderReads {

void TeamUnitsOfDef(int team, int defId, std::vector<int>& out) {
	out.clear();
	if (!teamHandler.IsValidTeam(team)) return;
	for (const CUnit* u : unitHandler.GetUnitsByTeam(team))
		if (u->unitDef != nullptr && u->unitDef->id == defId) out.push_back(u->id);
}

std::optional<std::pair<float, float>> MoveClick(int unit, float x, float z) {
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr || u->team != gu->myTeam) return std::nullopt;
	// The goal-cell rule appends its record just before reissuing the move.
	const auto records = Orders::GoalCellRecords(unit);
	if (records.empty()) return std::nullopt;
	const auto& last = records.back();
	if (last.restX != x || last.restZ != z) return std::nullopt;
	return std::pair{last.x, last.z};
}

int ActiveCommandId() {
	if (guihandler == nullptr) return 0;
	const int in = guihandler->inCommand;
	if (in < 0 || in >= static_cast<int>(guihandler->commands.size())) return 0;
	return guihandler->commands[in].id;
}

bool EstimatedPath(int unit, std::vector<float3>& out, size_t& fineCount) {
	out.clear();
	fineCount = 0;
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr || pathManager == nullptr) return false;
	const auto* ground = dynamic_cast<const CGroundMoveType*>(u->moveType);
	if (ground == nullptr || ground->GetPathID() == 0) return false;
	const auto* supcom = dynamic_cast<const CSupComGroundMoveType*>(ground);
	if (supcom != nullptr && supcom->GetDirectSteer()) return false;
	std::vector<int> starts;
	pathManager->GetPathWayPoints(ground->GetPathID(), out, starts);
	fineCount = starts.size() > 1 ? static_cast<size_t>(starts[1]) : out.size();
	return true;
}

bool GoalBlocked(int defId, const float3& goal) {
	if (!DrawSight::PosSeen(goal.x, std::max(goal.y, 0.0f), goal.z)) return false;
	const UnitDef* def = unitDefHandler->GetUnitDefByID(defId);
	if (def == nullptr || def->pathType == -1u) return true;
	const MoveDef* moveDef = moveDefHandler.GetMoveDefByPathType(def->pathType);
	if (moveDef == nullptr) return def->IsImmobileUnit();
	MoveTypes::CheckCollisionQuery query(moveDef, goal);
	return !moveDef->TestMoveSquare(query, goal, float3{}, true, false, false);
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
	// trial only (W021): which search gave each point, and whether the ground under it can be walked
	LOG("[KT1] ROUTE %s from=%.0f,%.0f to=%.0f,%.0f points=%d parts=%d", def->name.c_str(), from.x, from.z, to.x, to.z,
		static_cast<int>(out.size()), static_cast<int>(starts.size()));
	for (size_t i = 0; i < out.size(); ++i) {
		int part = -1;
		for (const int s : starts) part += (static_cast<int>(i) >= s) ? 1 : 0;
		LOG("[KT1] ROUTE point=%d part=%d at=%.0f,%.1f,%.0f speed=%.2f", static_cast<int>(i), part, out[i].x, out[i].y, out[i].z,
			CMoveMath::GetPosSpeedMod(*moveDef, out[i]));
	}
	return !out.empty();
}

} // namespace KT1::DrawOrderReads
