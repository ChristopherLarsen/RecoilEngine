/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
// KT1 ground and hover steering at final goals and queued waypoints.

#pragma once

#include <cstddef>

#include "Game/KT1/Core/Orders/OrderTypes.h"

namespace KT1::Core::Move {

// 03-093: a blocking cell may contain a mobile unit, a structure, and
// features at the same time. The first occupant alone cannot decide it.
template<class Cell, class Visit>
bool AnyOccupant(const Cell& cell, Visit&& visit)
{
	for (std::size_t i = 0, n = cell.size(); i < n; ++i)
		if (visit(cell[i])) return true;
	return false;
}

// 03-117: queue only when the move footprint fits the opening. The
// nominal width still determines whether traffic needs to go single file.
inline constexpr bool SingleFileGap(int open, int required, int maxOpen)
{
	return open >= required && open <= maxOpen;
}

// A queue may contain several footprint sizes. Each unit contributes
// half its width to the centre spacing.
inline constexpr float QueueSpacing(float width, float aheadWidth)
{
	return aheadWidth > 0 ? (width + aheadWidth) * 0.5f : width;
}

// Prefer the nearest predecessor in front, then the nearest behind.
// Same-distance ties must not depend on quad-field insertion order.
inline constexpr bool NearerPredecessor(float own, float candidate, int candidateId, float held, int heldId)
{
	if ((candidate < own) != (held < own)) return candidate < own;
	if (candidate == held) return candidateId < heldId;
	return candidate < own ? candidate > held : candidate < held;
}

// 03-101: the internal step finishing a cut move and the game's attack-move
// are movement too. A point parameter alone does not make an order a move.
inline constexpr bool TravelOrder(int id)
{
	constexpr int move = 10, patrol = 15, fight = 16, attack = 20, guard = 25; // DESIGN: engine command ids
	return id == move || id == patrol || id == fight || id == attack || id == guard ||
	       id == Orders::CUSTOM_WAYPOINT || id == Orders::CUSTOM_AMOVE;
}

// ferry-routes f (faf-re CUnitFerryTask sets UNITSTATE_ForceSpeedThrough while it flies the route out and back):
// a ferrying transport passes a travel point whatever order follows it, the unload included; its last order still stops
template<class Queue>
bool SpeedThrough(const Queue& queue, bool ferrying = false)
{
	return queue.size() > 1 && TravelOrder(queue[0].GetID()) && (ferrying || TravelOrder(queue[1].GetID()));
}

// set at game setup by the ferry rules: whether a unit is a transport with an active ferry route
inline bool (*ferryingHook)(int unitId) = nullptr;
inline bool Ferrying(int unitId) { return ferryingHook != nullptr && ferryingHook(unitId); }

// 03-101/102: a late Shift order can turn a final goal into a through point.
// Release only the stop for that goal, leaving a traffic hold or explicit stop intact.
inline constexpr bool ResumeTravel(bool braking, bool stop, bool queueHeld, bool through)
{
	return braking && !stop && !queueHeld && through;
}

// MOV-003 R2: the unit is in its goal radius at speed, and the place where it has to brake for the goal is still ahead. The
// command AI, which looks only every slow update, leaves the last stop to the drive then: its own stop order would set
// the unit down up to the goal radius short, whichever units stop in less than that.
inline constexpr bool BrakesAhead(bool driving, float speed, float stopDistance, float distanceLeft)
{
	return driving && speed > 0.0f && distanceLeft > stopDistance;
}

// M27P. PARITY: faf-re ai/IAiCommandDispatchImpl.cpp:1050-1068: a queued move's next order is given one tick after the
// arrival and moves the unit in that tick; a patrol's next leg is one tick later still. An order given in the step of the
// arrival here moves the unit in the next one, the first step of that tick at any rate; only the patrol waits, for one tick
// (M27P in sim-10hz-sites.tsv). No arrival yet: arrived is -1.
inline constexpr bool PatrolLegWaits(int arrived, int frame, int stepsPerSecond)
{
	constexpr int TICKS_A_SECOND = 10;
	const int tick = stepsPerSecond > TICKS_A_SECOND ? stepsPerSecond / TICKS_A_SECOND : 1;
	return arrived >= 0 && frame - arrived < tick;
}

// 03-103: the command AI can poll less often than flight advances. Keep the
// through speed for the next leg but never fly back and forth across its start.
inline constexpr bool ReachHoverPoint(float goalDistance, float step)
{
	return step >= goalDistance;
}

// 03-113: the first step after a refusal cannot use space reserved by the gap queue.
inline constexpr float RestartStep(float restart, float topSpeed, float room)
{
	const float step = restart < topSpeed ? restart : topSpeed;
	return room > 0.0f ? (step < room ? step : room) : 0.0f;
}

// 03-091: the base mover skips its path request if it thinks the unit has arrived.
// Recheck after reducing the stop radius. Raw movement never requests a path.
struct GoalCheck {
	bool arrived;
	bool requestPath;
};

inline constexpr GoalCheck CheckTighterGoal(float distanceSq, float radius, bool skippedPath, bool raw)
{
	const bool arrived = distanceSq <= radius * radius;
	return {arrived, skippedPath && !raw && !arrived};
}

// PARITY: faf-re ai/CAiPathNavigator.cpp:1656-1661, unit/core/Unit.cpp:13534-13555: a ground move has arrived when the unit stands in
// the goal's cell of one map unit, so there is no shortest move: a point in the next cell is driven to, however near it is.
inline constexpr int GoalCellOf(float v, float cell)
{
	const int n = int(v / cell);
	return (v < 0.0f && float(n) * cell != v) ? n - 1 : n;
}

inline constexpr bool LeavesCell(float fromX, float fromZ, float toX, float toZ, float cell)
{
	return GoalCellOf(fromX, cell) != GoalCellOf(toX, cell) || GoalCellOf(fromZ, cell) != GoalCellOf(toZ, cell);
}

// The radius of a plain move that starts within its radius (one cell) of a point in another cell: half a cell, the reach of the
// original's cell to each side of its middle, and for a point nearer than that a quarter, then an eighth of one, so that it still
// drives. Any other move keeps its radius.
inline constexpr float ShortMoveRadius(float distanceSq, float radius, bool leavesCell, float cell)
{
	if (!leavesCell || radius > cell || distanceSq > radius * radius)
		return radius;
	float reach = 0.5f * cell;
	while (reach > 0.125f * cell && distanceSq <= reach * reach)
		reach *= 0.5f;
	return radius < reach ? radius : reach;
}

// PARITY: faf-re ai/CAiPathNavigator.cpp:1656-1661: a move with another behind it ends in the goal's cell too, at whatever speed, and not
// a braking distance or a turn before it. The cell reaches half its size to each side of its middle, here the ordered point.
inline constexpr bool InGoalCell(float dx, float dz, float cell)
{
	const float half = 0.5f * cell;
	return dx <= half && dx >= -half && dz <= half && dz >= -half;
}

// Whether a unit within its arrival radius is there. PARITY: faf-re ai/CAiPathNavigator.cpp:1656-1661, 1878-1890: in the goal's cell alone; at a
// goal another unit stands on (`taken`) it goes on steering for it. A free goal keeps the radius, as the unit gets into the cell from there
inline constexpr bool ThereWithin(bool inRadius, bool taken, float x, float z, float gx, float gz, float cell)
{
	return inRadius && !(taken && LeavesCell(x, z, gx, gz, cell));
}

// Whether a unit that braked to rest `left` short of its stopping point drives again: beyond `least`, or at any distance while it `presses` for a
// goal another unit stands or stood on. PARITY: faf-re ai/CAiPathNavigator.cpp:1833-1862: that goal is tried again every 10 ticks
inline constexpr bool DrivesAgain(float speed, float left, float least, bool presses)
{
	return speed <= 0.0f && (presses || left > least);
}

// Whether a unit that drives on through its goal may take the next order now: a plain move's in the goal's cell; one with a wider reach
// (a guard's, a goal its footprint does not fit on) as soon as it is within that.
inline constexpr bool PassesGoal(float dx, float dz, float goalRadius, float extraRadius, float cell)
{
	return goalRadius > cell || extraRadius > 0.0f || InGoalCell(dx, dz, cell);
}

// A unit held on its last leg fails after a second without coming nearer. A turn on the spot towards the goal is progress too, one in
// orbit round it is not: it keeps its goal at the same side. best, now: the cosine of the angle off the goal.
inline constexpr float TURN_GAIN = 0.01f;   // DESIGN: well under a frame of the slowest turn, over float noise

inline constexpr bool TurnsToGoal(float best, float now) { return now > best + TURN_GAIN; }

} // namespace KT1::Core::Move
