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

// PTH-008 R5: a standing unit is in a gap when its footprint reaches into the passage (half as long as `depth`) and
// within the mover's own half width of its centre line. `along` and `across` are its offsets from the gap's centre
inline bool StandsInGap(float along, float across, float depth, float half, float otherHalf)
{
	const float a = (along < 0.0f)? -along: along;
	const float c = (across < 0.0f)? -across: across;
	return a < depth + otherHalf && c < half + otherHalf;
}

} // namespace KT1::Core::Move
