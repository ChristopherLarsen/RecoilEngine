/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: reads for ferry beacons, placement previews and queued paths (LUA-FREE D13).
// Draw code; no Sim/ include in its callers.

#ifndef KT1_HOST_DRAWORDERREADS_H
#define KT1_HOST_DRAWORDERREADS_H

#include <optional>
#include <utility>
#include <vector>

#include "System/float3.h"

namespace KT1::DrawOrderReads {

// Spring.GetTeamUnitsByDefs(team, defId) as LuaUI asks it for its own team: the team's units of that def, in the order the
// engine keeps the team's units. Empty for an unknown team.
void TeamUnitsOfDef(int team, int defId, std::vector<int>& out);

// Original click for our own unit's just-reissued goal-cell move, if any.
std::optional<std::pair<float, float>> MoveClick(int unit, float x, float z);

// Spring.GetActiveCommand's id (0: none), for older placement widgets that omit their command.
int ActiveCommandId();

// The allied mover's current estimated path, except while it is steering directly at its goal. The viewer is checked
// by the DrawView caller; fineCount mirrors the Lua's first path level. True means Lua returns a table, even when empty.
bool EstimatedPath(int unit, std::vector<float3>& out, size_t& fineCount);

// Spring.IsPosInLos and TestMoveOrder(terrain=true, objects=false, centerOnly=false). A hidden goal is never rejected.
bool GoalBlocked(int defId, const float3& goal);

// Spring.RequestPath(moveDef of defId, from, to, radius) from unsynced code (no path-manager state changes), then
// GetPathWayPoints; the path is deleted at once (the Lua's is when its userdata is collected). false: the def has no move
// def (an aircraft or a building) or no path was found; out is empty then.
bool PlanRoute(int defId, const float3& from, const float3& to, float radius, std::vector<float3>& out);

} // namespace KT1::DrawOrderReads

#endif
