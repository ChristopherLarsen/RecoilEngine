/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <algorithm>
#include <cmath>

// rr-straight-path (card MO2): a ground unit steers at the farthest point of its path that it can reach in a straight line
// PARITY: faf-re CAiPathNavigator.cpp:1496-1600 (the farthest point first, back to the nearest), 1637-1644 (points left behind), 1839-1852 (chosen again at half
// the way to it), 1651-1690 (the first stretch of the line looked at again each 7th tick)
namespace KT1::Core::Move {

inline constexpr float AHEAD_AGAIN = 0.5f;          // PARITY: CAiPathNavigator.cpp:1851
inline constexpr float AHEAD_PROBE = 4.0f;          // PARITY: CAiPathNavigator.cpp:1663-1669
// DESIGN: the original looks at 10 path nodes, far apart on open ground (its clusters). Ours are 2 squares apart all the way, so
// they are thinned: each one tried lies at three quarters of the way, along the path, to the one before it. Between the first one in
// reach and the last one out of it the range is halved until the two are neighbours: the farthest in reach, as the original's
inline constexpr float AHEAD_THIN = 0.75f;

// the point the way ahead starts from: a point is left behind once the next one is no farther off and in reach
// PARITY: faf-re CAiPathNavigator.cpp:1637-1644
template<class Distance, class Reach>
inline int LeaveBehind(int first, int count, Distance distance, Reach reach)
{
	while (first >= 0 && first + 1 < count && distance(first + 1) <= distance(first) && reach(first + 1))
		first++;
	return first;
}

// the last of the points from first to count - 1 that reach(i) allows, or -1; length(i): the way from point i to point i + 1
template<class Length, class Reach>
inline int FarthestAhead(int first, int count, Length length, Reach reach)
{
	if (first < 0 || first >= count)
		return -1;

	// the way to each point counts from one before the first, so that the first is not at 0
	float way = 1.0f;
	for (int i = first; i + 1 < count; i++)
		way += length(i);

	float next = way;
	int shut = count;   // the nearest point tried that is out of reach
	for (int i = count - 1; i >= first; i--) {
		if (way <= next || i == first) {
			if (reach(i)) {
				while (shut < count && shut - i > 1) {
					const int mid = i + (shut - i) / 2;
					(reach(mid)? i: shut) = mid;
				}
				return i;
			}
			shut = i;
			next = way * AHEAD_THIN;
		}
		if (i > first)
			way -= length(i - 1);
	}
	return -1;
}

// The way a unit drives while it steers at a point ahead: straight to that point, then on along the path. route holds the points of the
// path that are left; the ones up to the point nearest the target (the last, on a tie) are cut and the target takes their place.
// PARITY: CAiPathNavigator.cpp:1684-1718: the look ahead runs along the line to the point steered at, not along the path beside it
template<class Points, class Point, class DistSq>
inline void DrivenRoute(Points& route, const Point& target, DistSq distSq)
{
	int cut = -1;
	for (int i = 0; i < int(route.size()); i++) {
		if (cut < 0 || distSq(route[i], target) <= distSq(route[cut], target))
			cut = i;
	}
	if (cut < 0) {
		route.push_back(target);
		return;
	}
	route.erase(route.begin(), route.begin() + cut);
	route[0] = target;
}

// The farthest point is the costly look (up to the whole way to the goal), and an order to many units asks for it in one step. The
// original moves a unit once a tick, and one of its ticks is several of our steps (TICK_STEPS in SupComGroundMoveType.cpp): each unit
// looks at its own step of the tick, at most TICK_STEPS - 1 steps later, so before the original's next look.
// PARITY: faf-re CAiPathNavigator.cpp:1651-1655 (the navigator counts in ticks)
inline bool ChooseThisStep(int frame, int id, int tickSteps) { return (frame + id) % tickSteps == 0; }
// DESIGN: a goal this near the last one, in squares, is the same way still (a moving target followed): chosen at once
inline constexpr float AHEAD_SAME_GOAL = 4.0f;

inline bool ChooseAgain(float left, float whenChosen) { return left <= whenChosen * AHEAD_AGAIN; }

// how far along its line a unit looks again: footprint in squares, speed in squares a second
inline float AheadProbe(float footprint, float speed) { return std::max(footprint, speed) * AHEAD_PROBE; }

// the room a line needs on each side of the footprint, in squares. PARITY: CAiPathNavigator.cpp:622-650: a line along the grid is
// walked once, down the middle; any other twice, 0.4 of a cell off the middle on both axes, to either side
inline float LineRoom(float dx, float dz, bool alongGrid)
{
	const float len = std::sqrt(dx * dx + dz * dz);
	return (alongGrid || len <= 0.0f)? 0.0f: 0.4f * (std::fabs(dx) + std::fabs(dz)) / len;
}

} // namespace KT1::Core::Move
