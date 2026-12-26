/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdlib>

// rr-straight-path (card MO2): a ground unit steers at the farthest point of its path that it can reach in a straight line
// PARITY: faf-re CAiPathNavigator.cpp:1496-1600 (the farthest point first, back to the nearest), 1637-1644 (points left behind), 1839-1852 (chosen again at half
// the way to it), 1651-1690 (the first stretch of the line looked at again each 7th tick)
namespace KT1::Core::Move {

// Where a unit whose footprint is `size` squares wide stands on square `at` of its path, in squares: an odd size stands on the square's middle, an
// even one on its low edge, as the footprint tests count it (at - size / 2 on). Stock puts both on the edge.
// PARITY: faf-re Entity.cpp:8125-8129 (the footprint's first cell plus half its size), used by CAiPathNavigator.cpp:1949
constexpr float StandsAt(int at, int size) { return at + (size % 2) * 0.5f; }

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

// Whether a structure stands on the way since it was planned: the first of the points within `look` of the unit along the way that shut(i)
// says is closed, or -1. The planner puts no point on a structure, so such a path is out of date (a factory that closes its yard).
// PARITY: faf-re CAiPathNavigator.cpp:1651-1718: each 7th tick a unit looks at the stretch ahead, and plans again when a structure shuts it
template<class Length, class Shut>
inline int ShutAhead(int count, float look, Length length, Shut shut)
{
	float way = 0.0f;
	for (int i = 0; i < count; i++) {
		way += length(i);   // from the unit to point 0, then from each point to the next
		if (way > look)
			return -1;
		if (shut(i))
			return i;
	}
	return -1;
}
// DESIGN: a plan made less than a second ago is not made again: one that leads over a structure all the same is driven
inline constexpr bool PlansAgainAt(int frame, int plannedAt, int framesPerSecond) { return plannedAt < 0 || frame - plannedAt >= framesPerSecond; }

// how far along its line a unit looks again: footprint in squares, speed in squares a second
inline float AheadProbe(float footprint, float speed) { return std::max(footprint, speed) * AHEAD_PROBE; }

// The square a footprint of size squares, its middle at pos (in squares), counts as standing on: the first one under it, to the nearest
// square, halfway to the even one. PARITY: faf-re CAiPathNavigator.cpp:229-234, unit/core/Unit.cpp:360-372 (round to nearest, not cut down)
inline int FootCell(float pos, float size) {
	const float edge = pos - size * 0.5f, low = std::floor(edge), over = edge - low;
	const int cell = int(low);
	return cell + int(over > 0.5f || (over == 0.5f && (cell & 1) != 0));
}

// Every square the line from (x0, z0) to (x1, z1) runs through, in order, both ends too; false at the first that fits(x, z) refuses
template<class Fits>
inline bool CellsAlong(float x0, float z0, float x1, float z1, Fits fits)
{
	int x = int(std::floor(x0)), z = int(std::floor(z0));
	const int ex = int(std::floor(x1)), ez = int(std::floor(z1));
	const int sx = (ex > x)? 1: -1, sz = (ez > z)? 1: -1;
	const float dx = std::fabs(x1 - x0), dz = std::fabs(z1 - z0);
	// the way to the next edge on each axis, both multiplied by dx * dz: compared without a division
	float nx = ((sx > 0)? x + 1 - x0: x0 - x) * dz;
	float nz = ((sz > 0)? z + 1 - z0: z0 - z) * dx;

	for (int left = std::abs(ex - x) + std::abs(ez - z); ; left--) {
		if (!fits(x, z))
			return false;
		if (left <= 0)
			return true;
		if (z == ez || (x != ex && nx <= nz)) {
			x += sx;
			nx += dz;
		} else {
			z += sz;
			nz += dx;
		}
	}
}

// Whether a footprint can go straight from one square to another: along the grid the line is walked once, down the middle; any other twice,
// 0.4 of a square off the middle on both axes, to either side. A square that touches a wall is as good as any other.
// PARITY: faf-re CAiPathNavigator.cpp:553-650
template<class Fits>
inline bool CellsClear(int x0, int z0, int x1, int z1, Fits fits)
{
	const auto walk = [&](float ox, float oz) { return CellsAlong(x0 + ox, z0 + oz, x1 + ox, z1 + oz, fits); };
	if (x0 == x1 || z0 == z1)
		return walk(0.5f, 0.5f);
	if ((x1 > x0) == (z1 > z0))
		return walk(0.1f, 0.9f) && walk(0.9f, 0.1f);
	return walk(0.1f, 0.1f) && walk(0.9f, 0.9f);
}

} // namespace KT1::Core::Move
