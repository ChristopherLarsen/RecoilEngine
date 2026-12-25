/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
// KT1 PTH-008 v5 R4, R4b, R4e: a move goal covered by standing units (engine-free part of SupComGroundMoveType).

#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

namespace KT1::Core::Move {

struct CoverBox { float x, z, hx, hz; };

enum CoverClass { COVER_NONE = 0, COVER_CROSS = 1, COVER_STOP = 2, COVER_ARRIVE = 3 };

struct CoverParams {
	float nearDist;    // a footprint this near the goal covers it
	float laneReach;   // centres this near the goal can close a lane
	float laneShift;   // a lane may pass this far to either side of the goal
	float clearance;   // a lane needs this clearance to every footprint
	float moverHalf = 8.0f;   // the mover's half footprint (the way in, COVER_ARRIVE)
};

// the ways in tried to a clear goal, 22.5 degrees apart, from the goal outwards; +1 is a turn from +x towards +z
inline constexpr int COVER_WAYS = 16;
inline constexpr float COVER_WAY_DIRS[COVER_WAYS][2] = {
	{1.0f, 0.0f}, {0.92387953f, 0.38268343f}, {0.70710678f, 0.70710678f}, {0.38268343f, 0.92387953f},
	{0.0f, 1.0f}, {-0.38268343f, 0.92387953f}, {-0.70710678f, 0.70710678f}, {-0.92387953f, 0.38268343f},
	{-1.0f, 0.0f}, {-0.92387953f, -0.38268343f}, {-0.70710678f, -0.70710678f}, {-0.38268343f, -0.92387953f},
	{0.0f, -1.0f}, {0.38268343f, -0.92387953f}, {0.70710678f, -0.70710678f}, {0.92387953f, -0.38268343f},
};
inline constexpr float COVER_ROUND_CLEAR = 4.0f;   // DESIGN: the gap kept to the crowd going round it, half a square

struct CoverPoint { float x, z; };

// PTH-008 v5 R4e: the mover's own place at the goal is clear (no footprint overlaps or touches it there)
inline bool GoalPlaceClear(float gx, float gz, const std::vector<CoverBox>& standing, float half)
{
	for (const CoverBox& b: standing) {
		if (std::fabs(b.x - gx) - b.hx <= half && std::fabs(b.z - gz) - b.hz <= half)
			return false;
	}
	return true;
}

// a unit stands on the goal, whoever else stands round it. PARITY: the original looks at the path's last cell alone (faf-re
// ai/CAiPathNavigator.cpp:1872-1890). DESIGN: it then waits 10 ticks and asks for a new path; here the goal is full (COVER_STOP)
inline bool GoalTaken(float gx, float gz, const std::vector<CoverBox>& standing)
{
	for (const CoverBox& b: standing) {
		if (std::fabs(b.x - gx) < b.hx && std::fabs(b.z - gz) < b.hz)
			return true;
	}
	return false;
}

// DESIGN (MO3b): how far out toward the mover at (mx, mz) the crowd standing on the goal reaches: from the goal outwards, each one no further
// from those before it than the mover is wide (it cannot pass between them). Counted: those within 45 degrees of the way to the mover, and
// those on the goal itself; an arm of the crowd on another side is not in this one's way. 0: nobody stands at the goal
inline float CrowdRadius(float gx, float gz, float mx, float mz, const std::vector<CoverBox>& standing, float width)
{
	std::vector<std::pair<float, float>> rings;   // each one's nearest and farthest point from the goal
	rings.reserve(standing.size());
	for (const CoverBox& b: standing) {
		const float x = std::fabs(b.x - gx), z = std::fabs(b.z - gz);
		const float along = (b.x - gx) * (mx - gx) + (b.z - gz) * (mz - gz);
		const bool toward = (along > 0.0f && 2.0f * along * along >= (x * x + z * z) * ((mx - gx) * (mx - gx) + (mz - gz) * (mz - gz)));
		if (!toward && (x >= b.hx || z >= b.hz))
			continue;
		const float nx = std::max(x - b.hx, 0.0f), nz = std::max(z - b.hz, 0.0f);
		rings.emplace_back(std::sqrt(nx * nx + nz * nz), std::sqrt((x + b.hx) * (x + b.hx) + (z + b.hz) * (z + b.hz)));
	}
	std::sort(rings.begin(), rings.end());
	float r = 0.0f;
	for (const auto& [nearest, farthest]: rings) {
		if (nearest > r + width)
			break;
		r = std::max(r, farthest);
	}
	return r;
}

// a straight way from the goal outwards along (dx, dz) wider than the mover: a gap exactly as wide as it is not passed (R4c).
// The mover's footprint is a square that does not turn, as in GoalPlaceClear: on a slanted way it is wider than its side
inline bool CoverWayOpen(float gx, float gz, float dx, float dz, const std::vector<CoverBox>& standing, float half)
{
	for (const CoverBox& b: standing) {
		const float x = b.x - gx, z = b.z - gz;
		if (dx * x + dz * z + std::fabs(dx) * b.hx + std::fabs(dz) * b.hz <= 0.0f)
			continue;
		if (std::fabs(dx * z - dz * x) - (std::fabs(dz) * b.hx + std::fabs(dx) * b.hz) <= half * (std::fabs(dx) + std::fabs(dz)) + 0.01f)
			return false;
	}
	return true;
}

// the circle round the goal on which the mover's square, corners included, stays outside every footprint in the set
inline float CoverRoundRadius(float gx, float gz, const std::vector<CoverBox>& standing, float half)
{
	float r = 0.0f;
	for (const CoverBox& b: standing) {
		const float x = std::fabs(b.x - gx) + b.hx, z = std::fabs(b.z - gz) + b.hz;
		r = std::max(r, x * x + z * z);
	}
	return std::sqrt(r) + half * 1.41421356f + COVER_ROUND_CLEAR;
}

// the way to a clear goal for a mover at (mx, mz) outside the crowd: along the circle to the nearest open way in, then the goal.
// side: +1 or -1 round the circle. Empty: no way in is open. One point: the line to the goal is open
inline std::vector<CoverPoint> CoverRoute(float gx, float gz, float mx, float mz, const std::vector<CoverBox>& standing, float half, int side)
{
	const float x = mx - gx, z = mz - gz, len = std::sqrt(x * x + z * z);
	if (len < 0.01f || CoverWayOpen(gx, gz, x / len, z / len, standing, half))
		return {{gx, gz}};

	int from = 0;
	for (int k = 1; k < COVER_WAYS; k++) {
		if (COVER_WAY_DIRS[k][0] * x + COVER_WAY_DIRS[k][1] * z > COVER_WAY_DIRS[from][0] * x + COVER_WAY_DIRS[from][1] * z)
			from = k;
	}
	std::vector<CoverPoint> way;
	const float r = CoverRoundRadius(gx, gz, standing, half);
	for (int n = 0; n < COVER_WAYS; n++) {
		const float* d = COVER_WAY_DIRS[(from + side * n + COVER_WAYS) % COVER_WAYS];
		way.push_back({gx + d[0] * r, gz + d[1] * r});
		if (CoverWayOpen(gx, gz, d[0], d[1], standing, half)) {
			way.push_back({gx, gz});
			return way;
		}
	}
	return {};
}

// the lanes tried through the goal, 22.5 degrees apart (a lane is a line, so 8 cover every direction)
inline constexpr float COVER_LANE_DIRS[8][2] = {
	{1.0f, 0.0f}, {0.92387953f, 0.38268343f}, {0.70710678f, 0.70710678f}, {0.38268343f, 0.92387953f},
	{0.0f, 1.0f}, {-0.38268343f, 0.92387953f}, {-0.70710678f, 0.70710678f}, {-0.92387953f, 0.38268343f},
};

struct CoverResult { int cls = COVER_NONE; bool placeClear = false; int open = 0; float shift[8] = {}; std::vector<CoverBox> lane, cover; };

// standing: the standing units around the goal (any order; the result does not depend on it)
inline CoverResult ClassifyCover(float gx, float gz, const std::vector<CoverBox>& standing, const CoverParams& p)
{
	CoverResult r;
	std::vector<CoverBox>& lane = r.lane;
	std::vector<CoverBox>& cover = r.cover;
	for (const CoverBox& b: standing) {
		if ((b.x - gx) * (b.x - gx) + (b.z - gz) * (b.z - gz) > p.laneReach * p.laneReach)
			continue;
		lane.push_back(b);
		const float ex = std::max(std::fabs(gx - b.x) - b.hx, 0.0f);
		const float ez = std::max(std::fabs(gz - b.z) - b.hz, 0.0f);
		if (ex * ex + ez * ez <= p.nearDist * p.nearDist && (b.x != gx || b.z != gz))
			cover.push_back(b);
	}
	if (cover.size() < 2)
		return r;

	// inside: no line through the goal and one of them has all of them on one (closed) side
	for (const CoverBox& i: cover) {
		const float ix = i.x - gx, iz = i.z - gz;
		bool left = true, right = true;
		for (const CoverBox& j: cover) {
			const float c = ix * (j.z - gz) - iz * (j.x - gx);
			left &= (c >= 0.0f);
			right &= (c <= 0.0f);
		}
		if (left || right)
			return r;
	}

	// PTH-008 v5 R4e (parity: faf-re CAiPathNavigator, COGrid::UnitIsBlocked): a goal whose own place is clear, with a way in
	// wider than the mover, is reached by that way like any other goal; crossing and stopping are for a goal that is not
	r.placeClear = GoalPlaceClear(gx, gz, lane, p.moverHalf);
	if (r.placeClear) {
		for (const auto& d: COVER_WAY_DIRS) {
			if (CoverWayOpen(gx, gz, d[0], d[1], lane, p.moverHalf)) {
				r.cls = COVER_ARRIVE;
				return r;
			}
		}
	}

	std::vector<std::pair<float, float>> shut;
	shut.reserve(lane.size());
	for (int k = 0; k < 8; k++) {
		const float dx = COVER_LANE_DIRS[k][0], dz = COVER_LANE_DIRS[k][1];
		shut.clear();
		for (const CoverBox& b: lane) {
			float lo = std::numeric_limits<float>::max(), hi = -std::numeric_limits<float>::max();
			for (int c = 0; c < 4; c++) {
				const float px = b.x + ((c & 1)? b.hx: -b.hx) - gx;
				const float pz = b.z + ((c & 2)? b.hz: -b.hz) - gz;
				const float s = dx * pz - dz * px;
				lo = std::min(lo, s);
				hi = std::max(hi, s);
			}
			shut.emplace_back(lo - (p.clearance - 0.01f), hi + (p.clearance - 0.01f));
		}
		bool found = false;
		float best = 0.0f;
		const auto consider = [&](float o) {
			if (o < -p.laneShift || o > p.laneShift)
				return;
			for (const auto& iv: shut) {
				if (o > iv.first && o < iv.second)
					return;
			}
			const float a = std::fabs(o), ab = std::fabs(best);
			if (!found || a < ab || (a == ab && o < best)) {
				best = o;
				found = true;
			}
		};
		consider(0.0f);
		for (const auto& iv: shut) {
			consider(iv.first);
			consider(iv.second);
		}
		if (found) {
			r.open |= (1 << k);
			r.shift[k] = best;
		}
	}
	r.cls = (r.open != 0)? COVER_CROSS: COVER_STOP;
	return r;
}

// PTH-008 R4 (REQ: G0-PTHSLIDE [crowd_on_goal]): the tank comes up beside the crowd, then crosses by the gap, through the goal point. (px, pz): the
// lane's point beside the goal; (dx, dz): the way it is crossed, length 1. The lane's near end: outside every footprint of the crowd by
// ahead (the mover's half footprint and its clearance), as the stop is at the far end
inline CoverPoint CrossEntry(float px, float pz, float dx, float dz, const std::vector<CoverBox>& cover, float ahead)
{
	float back = 0.0f;
	for (const CoverBox& b: cover)
		back = std::max(back, std::fabs(dx) * b.hx + std::fabs(dz) * b.hz - ((b.x - px) * dx + (b.z - pz) * dz));
	return {px - dx * (back + ahead), pz - dz * (back + ahead)};
}

// L20192: what the mover near its goal does this frame. The goal crowd counts as contact only once the goal is STOP
// (GoalCrowdIsObstacle), so a goal read NONE at the order must be looked at again without waiting for contact:
// otherwise a mover held short by that crowd never touches it and stands with its move active.
struct CoverStep { bool recheck = false; bool stop = false; };

// ends: false while a mover whose goal is stood on still presses towards it (R4e "not clear"): contact alone does not stop that one
inline CoverStep CoverContactStep(int covered, bool inReach, bool contact, bool recheckDue, bool ends = true)
{
	CoverStep s;
	if (!inReach)
		return s;
	// KT1-FIX-1343: a STOP goal is looked at again too, so a blocker that leaves before contact releases it (no early
	// stop at a crowd that no longer covers the goal); a CROSS goal keeps its crossing
	s.recheck = ((covered == COVER_NONE || covered == COVER_STOP) && recheckDue);
	s.stop = (covered == COVER_STOP && contact && ends);
	return s;
}

// DS-000002 (FAF parity: CAiPathNavigator keeps steering for the goal, so a crowd that leaves lets the mover reach it and finish):
// a CROSS hold beyond the crowd looks at its goal again every recheck period; once the goal no longer reads CROSS (the crowd
// left or changed) the hold is released and the move is sent on to the goal itself.
inline bool CrossHoldRecheck(bool holding, bool recheckDue) { return holding && recheckDue; }
inline bool CrossHoldReleases(int reclassified) { return reclassified != COVER_CROSS; }

// L20192 / L20208 / KT1-T4-1321: the R4b stop arrives the move (progress Done) once. ExecuteMove's IsMovingTowards
// (checkProgress=false) stays true for the same goal, so nothing is re-sent, but its finish test (IsAtGoal) stayed false
// 13-14 elmos out (radius 8), so the unit stood with its Move active. After the stop the move counts as "at" that goal
// (the hold below, and atGoal set at the stop), so the command finishes; the next order (any other point) starts normally.
// stopped: the R4b stop ended the move to stopGoal; nearGoal: the unit is still within the contact reach of it.
// stopTag/frontTag: the stopped command's tag and the command asking now. A queued Move a few elmos away is another
// order: ExecuteMove finishes the first without StopMove, so the flag is still set when the next one asks
inline bool CoverStopHoldsOrder(bool stopped, bool sameGoal, bool nearGoal, long long stopTag, long long frontTag)
{
	return stopped && sameGoal && nearGoal && stopTag >= 0 && stopTag == frontTag;
}

// what the command AI's ExecuteMove does with a Move after the R4b stop (progress Done): IsMovingTowards is true for the same
// goal (no progress check), so the order is never re-sent; it finishes only if IsAtGoal is true: the hold, or the stop's own
// arrival mark (atGoal, L20208). Returns true when the order finishes
inline bool CoverStoppedMoveFinishes(bool holds, bool atGoalMarked)
{
	return holds || atGoalMarked;
}

} // namespace KT1::Core::Move
