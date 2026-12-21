/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

namespace KT1::Core::Move {

// DS-000151 (MOV-016 R12): an aircraft, parked or not, never blocks or pushes a ground unit. A landed one has lost its
// flying state and stands on the blocking map, so the unit's kind decides, not its state
inline bool AircraftIgnoredByGround(bool groundMover, bool otherIsAircraft) { return groundMover && otherIsAircraft; }

// A crossing outside the existing time window cannot contribute. The
// distances retain their original order and strict comparisons, including
// the boundary where a goal lies exactly at the crossing.
template<class OwnDistance, class OtherDistance>
inline bool ReachableCrossing(float room, float look, float need, float a, float b,
	OwnDistance own, OtherDistance other)
{
	if (room <= 0.0f || room > look || b <= -need)
		return false;
	return !(own() < a || other() < b);
}

} // namespace KT1::Core::Move
