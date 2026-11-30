/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: the order lines' reads DrawView.h has no call for (LUA-FREE D13 part 2, hud_orderribbons' ferry routes and move
// preview): a team's units of one def in the team list's order (Spring.GetTeamUnitsByDefs) and a planned route asked from
// unsynced code (Spring.RequestPath with GetPathWayPoints). Draw code; no Sim/ include in its callers.

#ifndef KT1_HOST_DRAWORDERREADS_H
#define KT1_HOST_DRAWORDERREADS_H

#include <vector>

#include "System/float3.h"

namespace KT1::DrawOrderReads {

// Spring.GetTeamUnitsByDefs(team, defId) as LuaUI asks it for its own team: the team's units of that def, in the order the
// engine keeps the team's units. Empty for an unknown team.
void TeamUnitsOfDef(int team, int defId, std::vector<int>& out);

// Spring.GetActiveCommand's id (0: none), for older placement widgets that omit their command.
int ActiveCommandId();

// Spring.RequestPath(moveDef of defId, from, to, radius) from unsynced code (no path-manager state changes), then
// GetPathWayPoints; the path is deleted at once (the Lua's is when its userdata is collected). false: the def has no move
// def (an aircraft or a building) or no path was found; out is empty then.
bool PlanRoute(int defId, const float3& from, const float3& to, float radius, std::vector<float3>& out);

} // namespace KT1::DrawOrderReads

#endif
