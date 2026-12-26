/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: a mover and the standing units in its way (PTH-002 R3a, case I), engine-free, tested in Test/Move.
// PARITY (faf-re, read for reference): any unit that did not move in the last tick, own, allied, enemy or at work, blocks the
// way ahead (func_IsSourceUnit mode 1, Unit::IsHigherPriorityThan), and the look ahead re-plans before contact
// (CAiPathNavigator, each 7th tick, up to 4 x the larger of footprint and top speed). A stuck move ends after more than 30
// ticks in a row with no change of position; any movement starts the count again (CAiPathNavigator mNoProgressTickCount).

#ifndef KT1_CORE_MOVE_STANDERS_H
#define KT1_CORE_MOVE_STANDERS_H

namespace KT1::Core::Move {

// How many standing units on the way are gone round from a distance. The old rule leaves a single one to the slide at contact.
inline constexpr int StandersGoneRound(bool singleToo) { return singleToo ? 1 : 2; }

// How long a refused look for a way round one standing unit rests, in steps. PARITY: the look ahead runs each 7th tick of 0.1 s.
// (A crowd keeps its own shorter interval.)
inline constexpr int StanderRelookSteps(int stepsPerSecond) { return 7 * stepsPerSecond / 10; }

// How long the mover has been at rest before a unit that made way goes back to its place, in steps. PARITY: 30 ticks of 0.1 s.
inline constexpr int YieldReturnSteps(int stepsPerSecond) { return 30 * stepsPerSecond / 10; }

// The way round what stands on the line to the goal, in the mover's own frame: u ahead along the line, v to its right. The
// obstacle spans u0..u1 and v0..v1; half is the mover's half footprint, clear the gap kept, len the distance to the goal.
struct WayRound {
	bool shortOfGoal;     // the obstacle ends far enough before the goal: only then is it gone round
	float nearU, farU;    // the two corners' distance ahead (nearU never behind the mover)
	float rightV, leftV;  // the corners' offset on either side
	int first;            // the side tried first, 1 right, -1 left: away from the obstacle's centre, else the shorter, else right
};

inline constexpr WayRound RoundStanders(float u0, float u1, float v0, float v1, float half, float clear, float len)
{
	WayRound w = {};
	w.shortOfGoal = !(u1 <= 0.0f || u1 > len - half + 0.01f);
	w.rightV = v1 + half + clear;
	w.leftV = v0 - half - clear;
	const float vc = 0.5f * (v0 + v1);
	w.first = (vc < -0.5f) ? 1 : ((vc > 0.5f) ? -1 : ((w.rightV <= -w.leftV) ? 1 : -1));
	const float nu = u0 - half - clear;
	w.nearU = (nu > 0.0f) ? nu : 0.0f;
	w.farU = u1 + half + clear;
	return w;
}

// The point the way round is judged against on a way that bends: the farthest of the route's points, taken in order, that the
// mover reaches in a straight line. count is the number of points, sees(i) that line to point i, near(i) that it lies within
// the look. -1: none, and the goal itself is judged against.
template<typename Sees, typename Near>
inline constexpr int FarthestSeen(int count, const Sees& sees, const Near& near)
{
	int last = -1;
	for (int i = 0; i < count && near(i) && sees(i); i++)
		last = i;
	return last;
}

// PARITY: faf-re CAiPathNavigator.cpp:1833-1863: a move ends where the unit stands once its position has not changed at all for more
// than 30 ticks of 0.1 s in a row. Any movement, a nudge too, starts the count again.
inline constexpr int STUCK_TICKS = 30, TICKS_PER_SECOND = 10;
inline constexpr bool StuckAtRest(int stillFrames, int framesPerSecond) { return stillFrames * TICKS_PER_SECOND > STUCK_TICKS * framesPerSecond; }

// The same rule for the order's own clock (PTH-002-G): one pushed about by its neighbours at the start had no speed of its own and counted as
// standing, so its order ended after 2.6 s, before they had let it out (L22879). Moved within the last tick: not standing.
inline constexpr bool MovedLately(int stillFrames, int framesPerSecond) { return stillFrames * TICKS_PER_SECOND < framesPerSecond; }

// A unit without headway that is not stuck, one only nudged, plans its path again in each look (a slow update) until the count is
// full, and after that once in `wait` steps (pfRepathMaxRateInFrames, in steps of the running rate).
constexpr bool NudgedPlansAgain(bool idling, bool counting, int frame, int lastPlan, int wait)
{
	return idling && (counting || frame >= lastPlan + wait);
}

// DESIGN: the count of refused steps once the unit was looked at for the engine's own movement and keeps ours. 1: refused at this place
// before, so its one push back off a structure is not given again and it comes to rest; 0: forgotten
inline constexpr int RefusedAfterLook(bool remembers) { return remembers ? 1 : 0; }

// DESIGN: the engine's net count of slow updates without headway, down by one when the unit gets on. It paces the searches for another way
inline constexpr int NextStuckCount(int count, bool idling, int limit)
{
	if (idling)
		return (count + 1 < limit) ? count + 1 : limit;
	return (count > 0) ? count - 1 : 0;
}

} // namespace KT1::Core::Move

#endif
