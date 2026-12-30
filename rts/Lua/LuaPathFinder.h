/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef LUA_PATH_FINDER_H
#define LUA_PATH_FINDER_H

#include <cstdint>

struct lua_State;
class CUnit;
class float3;
namespace KT1::Core::Move { class ReachRegions; }

// the answer of Spring.GetUnitReachablePoint (KT1 hook: the native move tracking asks the same fill)
struct UnitReachPoint {
	static constexpr int DEFAULT_SQUARES = 65536;   // the Lua call's default limit

	bool reached = false;             // the goal's square was reached
	bool limited = false;             // the limit was hit first (Lua: nil)
	float x = 0, z = 0;               // the footprint's centre on the visited square nearest the goal
	int visited = 0;                  // squares
	int cost = 0;                     // squares filled for this answer; fewer than visited when the area was known already
};

// The fill itself, synced main thread only. A movement goal uses the oriented stop footprint.
// Pickup probes keep their route check. False means no move class or no legal stop point.
// ordered, if present, is the original click for ranking alternate stops only.
// regions, if present: closed areas already filled, asked first and added to; the answer is the same, only cost differs.
// how the oriented stop footprint lies: 0 the same both ways, 1 its length along z, 2 along x
std::uint8_t GetUnitReachShape(const CUnit& unit);
bool GetUnitReach(const CUnit& unit, float gx, float gz, int maxSquares, UnitReachPoint& out, bool moveGoal = false, const float3* ordered = nullptr,
	KT1::Core::Move::ReachRegions* regions = nullptr);

// true: that fill, for a movement goal, surely does not reach (gx, gz); false: it has to be run. What it learns of the ground round the goals
// asked is kept for the same unit until `fresh` (KT1::Core::Move::ReachPockets)
bool GetUnitReachShut(const CUnit& unit, float gx, float gz, int maxSquares, bool fresh);

class LuaPathFinder {
public:
	static bool PushEntries(lua_State* L);
	static int PushPathNodes(lua_State* L, const int pathID);

private:
	static int RequestPath(lua_State* L);
	static int GetUnitReachablePoint(lua_State* L);
	static int CanUnitPathTo(lua_State* L);
	static int CanUnitPathToRect(lua_State* L);
	static int InitPathNodeCostsArray(lua_State* L);
	static int FreePathNodeCostsArray(lua_State* L);
	static int SetPathNodeCosts(lua_State* L);
	static int GetPathNodeCosts(lua_State* L);
	static int SetPathNodeCost(lua_State* L);
	static int GetPathNodeCost(lua_State* L);
};


#endif /* LUA_PATH_FINDER_H */
