/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
// KT1 ground and hover steering at final goals and queued waypoints.

#pragma once

#include "Game/KT1/Core/Orders/OrderTypes.h"

namespace KT1::Core::Move {

// 03-101: the internal step finishing a cut move and the game's attack-move
// are movement too. A point parameter alone does not make an order a move.
inline constexpr bool TravelOrder(int id)
{
	constexpr int move = 10, patrol = 15, fight = 16, attack = 20, guard = 25; // DESIGN: engine command ids
	return id == move || id == patrol || id == fight || id == attack || id == guard ||
	       id == Orders::CUSTOM_WAYPOINT || id == Orders::CUSTOM_AMOVE;
}

template<class Queue>
bool SpeedThrough(const Queue& queue)
{
	return queue.size() > 1 && TravelOrder(queue[0].GetID()) && TravelOrder(queue[1].GetID());
}

// 03-101/102: a late Shift order can turn a final goal into a through point.
// Release only the stop for that goal, leaving a traffic hold or explicit stop intact.
inline constexpr bool ResumeTravel(bool braking, bool stop, bool queueHeld, bool through)
{
	return braking && !stop && !queueHeld && through;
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

} // namespace KT1::Core::Move
