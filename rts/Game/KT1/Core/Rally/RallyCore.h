/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Rally core (LUA-FREE S15): factory rally orders and the factory exit of LuaRules/Gadgets/ord_rally.lua, and the
// exit rules of gamedata/fac_exit.lua. Pure; the future rule (Rules/Formations, rally part) reads the factory, the
// unit and its queue and gives the orders. No engine include. Command ids stay the rule's: here a command is a kind.
//
// Not ported: ord_rally.lua Exit and the side step (SIDE_STEP_ON false, EXIT_ONE_OWNER true: ground units take
// GroundExit, so that path never runs; it is deleted with the Lua), the HUD's message strings (the rule parses them).

#ifndef KT1_CORE_RALLY_RALLY_CORE_H
#define KT1_CORE_RALLY_RALLY_CORE_H

#include <cstdint>
#include <span>
#include <vector>

#include "Game/KT1/Core/Common/DetMath.h"

namespace KT1::Core::Rally {

using Num = DetMath::LuaNumber;
using UnitId = int32_t;

// ord_rally.lua KINDS, and everything else
enum class Kind : uint8_t { Move, Fight, Patrol, Guard, Other };

// one rally order: to a point (x, y, z) or, a guard, to a unit
struct RallyOrder {
	Kind kind = Kind::Move;
	bool point = true;
	Num x = 0, y = 0, z = 0;
	UnitId target = -1;
	bool operator==(const RallyOrder&) const = default;
};

// audit-waypoint-editing W2, W3 (the original's command graph: a factory's rally nodes drag and delete like a unit's
// waypoints): place i of a rally list moves to (x, y, z), a point order only; or is removed, the rest keep their order
template<class T> bool MoveRallyPoint(std::vector<T>& list, int32_t i, Num x, Num y, Num z) {
	if (i < 0 || i >= static_cast<int32_t>(list.size()) || !list[i].point) return false;
	list[i].x = x; list[i].y = y; list[i].z = z;
	return true;
}
template<class T> bool RemoveRallyOrder(std::vector<T>& list, int32_t i) {
	if (i < 0 || i >= static_cast<int32_t>(list.size())) return false;
	list.erase(list.begin() + i);
	return true;
}

// audit-waypoint-editing W5 (the original's copy-queue reissues a factory's queue, its rally with it): what a copy from a
// factory's rally list gives each target factory, in order. A guard on a unit is left out (rally_set takes points only);
// the first order replaces the target's rally unless append, the rest add to it
struct RallyCopy {
	UnitId factory = -1;
	size_t order = 0;                       // place in the source list
	bool add = false;
	bool operator==(const RallyCopy&) const = default;
};
template<class T> std::vector<RallyCopy> CopyRallyPlan(const std::vector<T>& orders, const std::vector<UnitId>& factories, bool append) {
	std::vector<RallyCopy> plan;
	for (const UnitId f: factories) {
		bool first = true;
		for (size_t i = 0; i < orders.size(); ++i) {
			if (!orders[i].point) continue;
			plan.push_back({f, i, append || !first});
			first = false;
		}
	}
	return plan;
}

// ord_rally.lua rally[fac] with Set and Clear
class RallyList {
public:
	// Set(fac, cmd, params, add): without add the list is replaced; at most MaxOrders kept (later ones dropped)
	void Set(const RallyOrder& order, bool add);
	void Clear() { orders.clear(); }
	bool Move(int32_t i, Num x, Num y, Num z) { return MoveRallyPoint(orders, i, x, y, z); }
	bool Remove(int32_t i) { return RemoveRallyOrder(orders, i); }
	std::span<const RallyOrder> Orders() const { return orders; }
	static int32_t MaxOrders();

private:
	std::vector<RallyOrder> orders;
};

// ord_rally.lua AllowCommand on a factory: Keep (taken as rally, refused to the engine) or Pass
enum class Allow : uint8_t { Pass, Keep };
struct AllowFacts {
	bool factory = false;
	Kind kind = Kind::Other;
	int32_t numParams = 0;          // -1: no params table
	Num px = 0, pz = 0;             // params[1], params[3] when numParams >= 3
	bool hasPosition = false;       // the factory's position was read
	Num fx = 0, fz = 0;
	int32_t xsize = 0, zsize = 0;   // the factory's world-axis footprint after rotation, squares
	bool targetValid = false;       // numParams == 1: params[1] is a valid unit
	bool targetFactory = false;
	bool fromLua = false;
};
Allow AllowRally(const AllowFacts& f);

// SP5a: what a mobile factory's own rally orders keep. PARITY: its attached factory (units/ZXA0002/ZXA0002_unit.bp:48-55) takes a move, a patrol
// and a guard, as any factory. Never an attack-move: it is a STRUCTURE (:3), which the order leaves out (lua/SimCallbacks.lua:288-290: "there
// is no sim command to issue attack move rally points for factories"; lua/ui/game/orders.lua:1343)
constexpr Kind MobileRally(bool patrol, int32_t numParams) {
	if (numParams >= 3) return patrol ? Kind::Patrol : Kind::Move;   // DESIGN: a point order has x, y, z
	return !patrol && numParams == 1 ? Kind::Guard : Kind::Other;
}
constexpr bool RallyTakes(bool mobile, Kind kind) { return kind != Kind::Other && !(mobile && kind == Kind::Fight); }

// build facing 0..3 (south, east, north, west): the forward vector (ord_rally.lua FWD)
void Forward(int32_t facing, Num& fx, Num& fz);

// one exit point { side, fwd }, map units (fac_gap_values.lua EXIT_POINTS; customParams eco_side_x / _z mirrored)
struct ExitPoint {
	Num side = 0, fwd = 0;
};
// the point turned with the factory, map units on the map's axes (playtest bug 32: a model's ramps turn with it)
ExitPoint TurnExit(const ExitPoint& pt, int32_t facing);
// the exit point nearest the place (dx, dz) from the factory's centre, elmos; -1: it has none
int32_t NearestExit(std::span<const ExitPoint> points, int32_t facing, Num dx, Num dz);

// the ways off a factory's platform for a unit that is to go to (gx, gz), elmos from the factory's centre; the best first. Each leaves
// straight over the edge its exit point lies at. halfX, halfZ: the footprint's half sides on the map
struct WayOut {
	Num x = 0, z = 0;          // where to steer, just past the edge, elmos from the centre
	Num dirX = 0, dirZ = 0;    // the way over the edge
	bool straight = false;     // the goal itself lies on this way, outside
	Num dist = 0;              // squared, from there to the goal
};
void WaysOut(std::span<const ExitPoint> points, int32_t facing, Num halfX, Num halfZ, Num gx, Num gz, std::vector<WayOut>& out);

// customParams eco_side_x / eco_side_z: two points, mirrored
void MirroredPoints(Num sideX, Num sideZ, std::vector<ExitPoint>& out);

// the frames a released land unit is held still (ECO-012 v4 R3 (b)): floor(MOVE_OFF_DELAY * gameSpeed + 0.5)
int32_t MoveOffDelayFrames(Num delaySeconds, int32_t gameSpeed);

// GroundExit: one order of a ground unit's whole exit queue
struct ExitOrder {
	RallyOrder order;
	bool shift = false;
	bool internal = false;   // the exit legs (CMD.OPT_INTERNAL)
	bool anchor = false;     // DS-000084: the start of a Patrol-first rally's loop, not one of the rally's own orders
};
struct QueuedView {          // a queued order of the new unit
	bool move = false;
	bool point = false;
	Num x = 0, z = 0;
};
struct GroundExitFacts {
	Num fx = 0, fz = 0;
	int32_t facing = 0;
	int32_t facXsize = 0, facZsize = 0;     // squares
	int32_t unitXsize = 0, unitZsize = 0;
	std::span<const ExitPoint> points;      // empty: none
	std::span<const RallyOrder> rally;      // the factory's (or the assisted factory's) list
	std::span<const bool> guardValid;       // per rally order: a guard's target is still valid
	bool rest = false;                      // FAC-002 R10: the assisted factory is valid
	Num restX = 0, restZ = 0;
	int32_t restFacing = 0;
	Num exitSide = 0, exitFwd = 0;          // map units (fac_gap_values.lua EXIT_SIDE, EXIT_FWD; 4 and 4 by default)
};
// the engine's own steps only (moves near the factory): else the exit is left alone
bool EngineStepsOnly(std::span<const QueuedView> queue, Num fx, Num fz);

// AI-020-C: only an AI builder skips the drive out of its factory; an AI army unit is driven like a player's.
inline bool SkipsDrive(bool aiTeam, bool builder) { return aiTeam && builder; }
// the orders to give, in order (y left 0: the rule reads the ground height)
void GroundExit(const GroundExitFacts& f, std::vector<ExitOrder>& out);

// A factory has a rally point of its own from the start: 5 map units ahead of its middle, a shipyard 10. Aircraft and ships of a factory
// without a rally go there; land units are driven there (RallyDrive.cpp). PARITY:faf-re ai/CAiBuilderImpl.cpp:359-404,
// resource/blueprints/RUnitBlueprint.cpp:475-476, units.nx2 UEB0103 InitialRallyZ and its likes
RallyOrder OwnRally(Num fx, Num fz, int32_t facing, bool shipyard);
// an aircraft flies straight to that point: its launch leg is kept only in front of a rally that was set (FactoryUnit.lua:145-161)
inline bool KeepsLaunch(bool fly, bool ownRally) { return fly && !ownRally; }

// DESIGN (L24584): a plane is at its last point within a second of its flight and circles it from then on (AirMove/PassThrough.h). A factory's
// own rally lies nearer than that, so a new plane was there while still over the pad and turned into its circle on it. That order stands until
// the whole aircraft is clear of the factory's footprint, over whichever edge. It never stands still in the air, so it always gets clear.
// dx, dz: from the factory's middle; halfX, halfZ: its footprint's half sides on the map, turned with it; hull: half the aircraft's length. Elmos
bool OverFactory(Num dx, Num dz, Num halfX, Num halfZ, Num hull);

// SeaFactoryUnit.lua CalculateRollOffPoint: a naval factory's roll-off. The side point takes the build point's lateral, and
// its forward is scaled by NAVAL_BASE + NAVAL_STEP * sizeZ before ranking; no correction: the base exit points
struct ExitCorrection {
	bool naval = false;
	Num lateral = 0;   // map units: the build point's offset along the factory's side axis
	Num sizeZ = 0;     // the built unit's length, map units (the original's SizeZ is the hull's box, not its footprint)
	Num clear = 0;     // map units ahead at the least: the whole hull past the dock before it turns. DESIGN: our docks are not the original's
	bool fly = false;  // the built unit flies: no side point (T36 launch leg is its exit; R3d side hop made a redundant loop)
};

// naval and land units (never aircraft): R3d's side point (the world point of the exit point nearest the first rally point); false: none
bool SidePoint(Num fx, Num fz, int32_t facing, std::span<const ExitPoint> points, const RallyOrder& first, Num& x, Num& z);
bool SidePoint(Num fx, Num fz, int32_t facing, std::span<const ExitPoint> points, const RallyOrder& first,
               const ExitCorrection& correction, Num& x, Num& z);

// DS-000171 PARITY: FactoryUnit.lua CalculateRollOffPoint: the turn (degrees from the factory's front towards its side axis) in
// which a product stands on the build point: the product's own, else that of the exit point nearest the rally, the first on a tie
struct BuildSpinFacts {
	Num fx = 0, fz = 0;
	int32_t facing = 0;
	std::span<const ExitPoint> points;     // empty: no turn
	std::span<const Num> spins;            // one per point; none for a point: no turn
	const RallyOrder* first = nullptr;     // the first rally order; none: the default rally ahead
	const Num* own = nullptr;              // the product's own turn
	bool winged = false;                   // nose-driven aircraft leave straight for the default rally
};
Num BuildSpin(const BuildSpinFacts& f);

// Rebuild: which of the unit's queued orders are the engine's steps to drop (by tag)
struct QueueEntry {
	int32_t cmd = 0;
	bool move = false;
	bool waypoint = false;   // 39401, the orders gadget's waypoint step
	bool point = false;
	Num x = 0, z = 0;
	int32_t tag = 0;
};
// `rallyCmds`: the rally orders' command ids in order; `given`: how many were given. Each patrol that does not follow a
// patrol has its loop's start in front of it (DS-000244). False: the queue's tail is not the rally any more (leave the unit
// alone for good). `spot`: how far out the engine looks for its empty spot (CFactory::SendToEmptySpot), elmos; 0: not given
constexpr int32_t PATROL_CMD = 15;   // DESIGN: CMD_PATROL
bool RebuildDrops(std::span<const QueueEntry> queue, std::span<const int32_t> rallyCmds, int32_t given, bool fly, bool side,
                  bool hasSideTag, int32_t sideTag, Num fx, Num fz, std::vector<int32_t>& drop, Num spot = 0);

// gamedata/fac_exit.lua (REQ FAC-002 v2 R2, R4, R5, R7)
bool PadFree(Num dist, Num sideA, Num sideB, Num fraction, bool destroyed);
Num ShipExitOffset(Num base, Num step, Num length);
struct WorldPoint {
	Num x = 0, z = 0;
};
int32_t NearestExit(std::span<const WorldPoint> exits, Num rx, Num rz);   // 0-based; -1: none
Num PassLimit(Num rolloff, Num margin);

} // namespace KT1::Core::Rally

#endif
