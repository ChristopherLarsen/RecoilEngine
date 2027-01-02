/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: how a giant, whose class walks through buildings, skirts the large ones on its way. Engine-free, tested in Test/Move.
// DESIGN (owner, 2027-01-02; QA/2027-01-02/giants-around/DESIGN.md): a small effort only. The straight line to the target is cut into
// steps and lanes; the cheapest way over them is taken, where ground deep in a large building costs the most, its edge little, a lane
// changed a little too. By construction there is no step back and none more than 45 degrees off the line, and the straight way through
// is always one of the choices: nothing here can stop or trap it. The extra way of an order has a budget.

#ifndef KT1_CORE_MOVE_GIANTWAY_H
#define KT1_CORE_MOVE_GIANTWAY_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace KT1::Core::Move::GiantWay {

constexpr float CELL = 8.0f;             // DESIGN: elmos, a step along the line and a lane beside it
constexpr int LANES = 8;                 // DESIGN: lanes to either side
constexpr int STEPS = 48;                // DESIGN: steps looked ahead
constexpr float OUTWARD = 0.25f;         // DESIGN: outwards only while the target stays within this slope of the line (about 15 degrees)
constexpr float OFF_COS = 0.643f;        // DESIGN: 50 degrees: an aim further off the way to the target is not taken
constexpr float BUDGET_SHARE = 0.10f;    // DESIGN (owner): the extra way of an order, of its straight length
constexpr float BUDGET_LEAST = 40.0f;    // DESIGN (owner): or one large building's width, elmos
constexpr int LARGE_SQUARES = 3;         // DESIGN (owner: factories, generators and up): the least side of a large building, squares
constexpr int SHIFT_COST = 4, DEEP_COST = 4;   // DESIGN: a lane changed, and a step at each cell of depth

struct Point { float x = 0, z = 0; };
struct Box { float x = 0, z = 0, hx = 0, hz = 0; };   // a building's middle and half sides
struct Line {                            // from a to b; u its direction
	Point a, b, u;
	float length = 0;
	float Along(Point p) const { return (p.x - a.x) * u.x + (p.z - a.z) * u.z; }
	float Aside(Point p) const { return (p.z - a.z) * u.x - (p.x - a.x) * u.z; }
	Point At(float s, float t) const { return {a.x + u.x * s - u.z * t, a.z + u.z * s + u.x * t}; }
};

inline Line LineOf(Point a, Point b) {
	Line l{a, b, {}, std::sqrt((b.x - a.x) * (b.x - a.x) + (b.z - a.z) * (b.z - a.z))};
	if (l.length > 0) l.u = {(b.x - a.x) / l.length, (b.z - a.z) / l.length};
	return l;
}

inline bool Large(int xsize, int zsize) { return std::min(xsize, zsize) >= LARGE_SQUARES; }
inline float Budget(float straight) { return std::max(straight * BUDGET_SHARE, BUDGET_LEAST); }

// 0 clear of them all; else 1 at the edge of the deepest, one more for each cell further in. half: the giant's half width
inline int Deep(Point p, const std::vector<Box>& boxes, float half) {
	float d = 0;
	for (const Box& b : boxes) d = std::max(d, std::min(b.hx + half - std::fabs(p.x - b.x), b.hz + half - std::fabs(p.z - b.z)));
	return d > 0 ? 1 + static_cast<int>(d / CELL) : 0;
}

// where to steer from p instead of at the line's end; false: straight at it. left: what is left of the order's budget, elmos
inline bool Aim(const Line& line, Point p, float left, const std::vector<Box>& boxes, float half, Point& aim) {
	constexpr int W = 2 * LANES + 1, NONE = 1 << 28;
	constexpr float DIAGONAL = 0.41421356f * CELL;   // DESIGN: what a step to the next lane is longer, elmos
	constexpr float EPS = 0.001f;
	const float s0 = line.Along(p), t0 = line.Aside(p), rem = line.length - s0;
	if (boxes.empty() || !(rem >= 2 * CELL) || !(std::fabs(t0) < (LANES + 0.5f) * CELL)) return false;
	const int n = std::min(STEPS, static_cast<int>(rem / CELL));
	const bool whole = (n + 1) * CELL > rem;      // the line's end is in reach: the way ends on it
	const int from = static_cast<int>(std::floor(t0 / CELL + 0.5f));
	const auto at = [&](int k, float t) { return line.At(s0 + k * CELL, t); };

	// the way straight to the end is clear: nothing to skirt, also for one that stands a little beside the line
	bool clear = true;
	for (int k = 1; k <= n && clear; ++k) clear = Deep(at(k, t0 * (1.0f - k * CELL / rem)), boxes, half) == 0;
	if (clear) return false;

	std::array<std::array<int16_t, W>, STEPS + 1> deep{};
	int any = 0;
	for (int k = 1; k <= n; ++k)
		for (int l = 0; l < W; ++l) any |= deep[k][l] = static_cast<int16_t>(Deep(at(k, (l - LANES) * CELL), boxes, half));
	if (any == 0) return false;

	std::array<int, STEPS + 1> way{};
	bool found = false;
	for (int dear = 1; dear <= 8 && !found; dear *= 2) {   // DESIGN: over the budget, a lane changed costs double, to eight times
		std::array<int, W> cost;
		cost.fill(NONE);
		cost[from + LANES] = 0;
		std::array<std::array<int8_t, W>, STEPS + 1> back{};
		for (int k = 1; k <= n; ++k) {
			std::array<int, W> next;
			next.fill(NONE);
			const float beyond = rem - k * CELL;
			for (int l = -LANES; l <= LANES; ++l) {
				if (std::abs(l) * CELL > beyond + CELL * 0.5f) continue;   // it could not come back to the line in time
				for (const int step : {0, 1, -1}) {
					const int f = l - step;
					if (std::abs(f) > LANES || cost[f + LANES] >= NONE) continue;
					if (std::abs(l) > std::abs(f) && std::abs(l) * CELL > OUTWARD * beyond) continue;
					const int c = cost[f + LANES] + deep[k][l + LANES] * DEEP_COST + (step != 0 ? SHIFT_COST * dear : 0);
					if (c < next[l + LANES]) { next[l + LANES] = c; back[k][l + LANES] = static_cast<int8_t>(f); }
				}
			}
			cost = next;
		}
		int end = 0, best = NONE;
		for (int m = 0; m <= (whole ? 0 : LANES); ++m)
			for (const int l : {m, -m})
				if (const int c = cost[l + LANES]; c < NONE && c + m * SHIFT_COST * dear < best) { best = c + m * SHIFT_COST * dear; end = l; }
		if (best >= NONE) return false;
		way[n] = end;
		for (int k = n; k > 0; --k) way[k - 1] = back[k][way[k] + LANES];
		int shifts = std::abs(end);           // what is not back on the line yet has to come back
		for (int k = 1; k <= n; ++k) shifts += std::abs(way[k] - way[k - 1]);
		found = shifts * DIAGONAL <= left;
	}
	if (!found || std::all_of(way.begin(), way.begin() + n + 1, [](int l) { return l == 0; })) return false;

	// the farthest point of the way that a straight line reaches for no more than the way itself costs
	std::array<int, STEPS + 1> paid{};
	for (int k = 1; k <= n; ++k) paid[k] = paid[k - 1] + deep[k][way[k] + LANES];
	int to = 1;
	for (int k = n; k > 1; --k) {
		const float t = way[k] * CELL;
		if (std::fabs(t - t0) > k * CELL + EPS) continue;
		int c = 0;
		for (int i = 1; i <= k && c <= paid[k]; ++i) c += Deep(at(i, t0 + (t - t0) * i / k), boxes, half);
		if (c <= paid[k]) { to = k; break; }
	}
	if (to == n && whole) return false;
	aim = at(to, way[to] * CELL);
	const float ax = aim.x - p.x, az = aim.z - p.z, bx = line.b.x - p.x, bz = line.b.z - p.z;
	return ax * bx + az * bz >= OFF_COS * std::sqrt(ax * ax + az * az) * std::sqrt(bx * bx + bz * bz);
}

// a giant in a row that skirts a building: does it keep to its own way (from p to its end place), or go to the place that moves with
// the leader? It keeps to it while that place lies within 45 degrees of it, or alongside: the place may stand for a moment, and the
// giant would turn into it almost sideways
inline bool KeepsWay(Point p, Point end, Point place) {
	constexpr float ALONGSIDE = LANES * CELL;      // DESIGN: no more than it may have gone aside
	const Line way = LineOf(p, end);
	const float on = way.Along(place), off = std::fabs(way.Aside(place));
	return way.length > 0 && (on > off || (off <= ALONGSIDE && on > -ALONGSIDE));
}

// what one mover keeps between its looks. Plain values: it is copied with the mover
struct Track {
#if defined(USING_CREG)
	CR_DECLARE_STRUCT(Track)         // engine builds only, as HoverLean.h; bound in SupComGroundMoveType.cpp
#endif
	float goalX = 0, goalZ = 0;      // the order it counts for
	float budget = 0, spent = 0;     // elmos of extra way
	float ax = 0, az = 0;            // the line it looks along: its start and its end
	float bx = 0, bz = 0;
	float lastX = 0, lastZ = 0;      // where it was at its last look
	float aimX = 0, aimZ = 0;
	int32_t next = 0;                // the step of the next look
	bool started = false, aims = false;
};

// the order and the line: a new order has a new budget, a target off the line a new line. True: look now
inline bool Follow(Track& w, Point p, Point goal, Point target, int32_t step) {
	constexpr float SAME = CELL, ON_LINE = 1.5f * CELL;   // DESIGN: a place that moves with a leader, or the next path point of one way
	const auto apart = [](float x, float z, Point q) { return (q.x - x) * (q.x - x) + (q.z - z) * (q.z - z); };
	bool fresh = false;
	if (!w.started || apart(w.goalX, w.goalZ, goal) > SAME * SAME) {
		w = Track{};
		w.started = fresh = true;
		w.goalX = goal.x; w.goalZ = goal.z;
		w.budget = Budget(std::sqrt(apart(goal.x, goal.z, p)));
	} else if (apart(w.bx, w.bz, target) > 0) {
		const Line old = LineOf({w.ax, w.az}, {w.bx, w.bz});
		fresh = std::fabs(old.Aside(target)) > ON_LINE || old.Along(target) <= old.Along(p);
	}
	if (fresh) { w.ax = w.lastX = p.x; w.az = w.lastZ = p.z; w.next = step; w.aims = false; }
	w.bx = target.x; w.bz = target.z;
	const bool there = w.aims && apart(w.aimX, w.aimZ, p) < CELL * CELL * 0.25f;
	return there || step >= w.next;
}

// the look itself, for the line Follow keeps
inline void Look(Track& w, Point p, const std::vector<Box>& boxes, float half, int32_t step, int32_t every) {
	const Line line = LineOf({w.ax, w.az}, {w.bx, w.bz});
	const Line was = LineOf({w.lastX, w.lastZ}, p);
	w.spent += std::max(0.0f, was.length - (line.Along(p) - line.Along({w.lastX, w.lastZ})));
	w.lastX = p.x; w.lastZ = p.z;
	w.next = step + every;
	Point aim;
	w.aims = Aim(line, p, w.budget - w.spent, boxes, half, aim);
	if (w.aims) { w.aimX = aim.x; w.aimZ = aim.z; }
}

} // namespace KT1::Core::Move::GiantWay

#endif
