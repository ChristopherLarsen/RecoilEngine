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

// PARITY: faf-re CAiSteeringImpl.cpp:568-582, 376-398, 600-735. Two movers that come at each other: of one army only the lower one steps
// aside, and the one that outranks it brakes while the other swings out. It does not brake for a mate of its formation, nor as a
// ship or giant for a smaller unit. A mover of any other army, allied ones too, is given way to by whoever sees it.
// DESIGN `atGoal`: one of the two is about to arrive (a patrol turning at its point). The arriving one goes on and the leaving one steps
// aside, whatever the rank: with the braking rule the two stood nose to nose on the point (ORD-004-R, L21325, L21328).
enum class HeadOn { Aside, Brake, Keep };
inline constexpr HeadOn HeadOnPart(bool sameArmy, bool outranks, bool sameFormation, bool bigAgainstSmall, bool atGoal = false)
{
	if (sameArmy && atGoal)
		return HeadOn::Aside;
	if (!sameArmy || !outranks)
		return HeadOn::Aside;
	return (sameFormation || bigAgainstSmall)? HeadOn::Keep: HeadOn::Brake;
}

// How far the step aside goes. Wide: to a point beside the other (PARITY: faf-re CAiSteeringImpl.cpp:327-335, 700-735). The original takes
// that point only where the footprint fits, and does nothing where it does not. DESIGN `room` false (a corridor, PTH-002-E): both step one
// footprint aside and neither brakes, or five against five stand nose to nose in a lane three wide (L21346).
enum class HeadOnStep { None, Wide, Short };
inline constexpr HeadOnStep HeadOnStepOf(HeadOn part, bool room)
{
	if (part == HeadOn::Keep || (part == HeadOn::Brake && room))
		return HeadOnStep::None;
	return room? HeadOnStep::Wide: HeadOnStep::Short;
}

// When a standing unit on the way is planned round again: each unit once, then no sooner than `again` frames later, since a way with no other
// route leads through it every time (DESIGN: the original plans again at each look, CAiPathNavigator.cpp:1705-1718)
inline constexpr bool PlansAgain(int stander, int lastStander, int frame, int lastFrame, int again)
{
	return stander >= 0 && (stander != lastStander || frame >= lastFrame + again);
}

// PARITY: faf-re CAiPathFinder.cpp:897-945, CAiPathNavigator.cpp:1684-1718. The first search does not look at units; on the way the unit looks
// ahead 4 x the larger of its footprint and its top speed (map squares, squares a second) and plans round what stands there. So a
// standing unit makes a square dear only that near to where the search starts. dx, dz: squares from the start.
inline constexpr bool PlansRound(int dx, int dz, float footprint, float speedPerSecond)
{
	const float look = 4.0f * (footprint > speedPerSecond ? footprint : speedPerSecond);
	return static_cast<float>(dx * dx + dz * dz) <= look * look;
}

// PTH-002-G. The max-res search steps two squares at a time, so it only reaches every second row and column, counted from the start. A gap just
// as wide as the unit can lie on the rows it never tests. OtherStart gives the three starts beside the unit's square that reach the rest: the
// next row, the next column, both; each on the side the unit is nearer to. x, z: the unit's place in squares.
// PARITY: the original's search steps one cell of its grid at a time (faf-re PathTables.cpp:242-280 AddAdjacentCells), so no gap depends on where a unit starts.
struct OtherSquare { int x, z; };
inline constexpr OtherSquare OtherStart(float x, float z, int which)
{
	const int sx = static_cast<int>(x), sz = static_cast<int>(z);
	const int nx = sx + ((x - sx) < 0.5f && sx > 0? -1: 1);
	const int nz = sz + ((z - sz) < 0.5f && sz > 0? -1: 1);
	return {which == 0? sx: nx, which == 1? sz: nz};
}

// Another start is only worth a search when this one ran out of squares to test: not when it hit its node limit, nor when the unit is at its goal
inline constexpr bool TriesOtherStart(bool reached, bool startAtGoal, unsigned tested, unsigned limit)
{
	return !reached && !startAtGoal && tested < limit;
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
