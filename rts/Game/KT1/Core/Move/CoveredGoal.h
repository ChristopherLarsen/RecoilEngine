/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
// KT1 PTH-008 v4 R4, R4b: a move goal covered by standing units (engine-free part of SupComGroundMoveType).

#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

namespace KT1::Core::Move {

struct CoverBox { float x, z, hx, hz; };

enum CoverClass { COVER_NONE = 0, COVER_CROSS = 1, COVER_STOP = 2 };

struct CoverParams {
	float nearDist;    // a footprint this near the goal covers it
	float laneReach;   // centres this near the goal can close a lane
	float laneShift;   // a lane may pass this far to either side of the goal
	float clearance;   // a lane needs this clearance to every footprint
};

// the lanes tried through the goal, 22.5 degrees apart (a lane is a line, so 8 cover every direction)
inline constexpr float COVER_LANE_DIRS[8][2] = {
	{1.0f, 0.0f}, {0.92387953f, 0.38268343f}, {0.70710678f, 0.70710678f}, {0.38268343f, 0.92387953f},
	{0.0f, 1.0f}, {-0.38268343f, 0.92387953f}, {-0.70710678f, 0.70710678f}, {-0.92387953f, 0.38268343f},
};

struct CoverResult { int cls = COVER_NONE; int open = 0; float shift[8] = {}; std::vector<CoverBox> lane, cover; };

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

// L20192: what the mover near its goal does this frame. The goal crowd counts as contact only once the goal is STOP
// (GoalCrowdIsObstacle), so a goal read NONE at the order must be looked at again without waiting for contact:
// otherwise a mover held short by that crowd never touches it and stands with its move active.
struct CoverStep { bool recheck = false; bool stop = false; };

inline CoverStep CoverContactStep(int covered, bool inReach, bool contact, bool recheckDue)
{
	CoverStep s;
	if (!inReach)
		return s;
	// KT1-FIX-1343: a STOP goal is looked at again too, so a blocker that leaves before contact releases it (no early
	// stop at a crowd that no longer covers the goal); a CROSS goal keeps its crossing
	s.recheck = ((covered == COVER_NONE || covered == COVER_STOP) && recheckDue);
	s.stop = (covered == COVER_STOP && contact);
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
