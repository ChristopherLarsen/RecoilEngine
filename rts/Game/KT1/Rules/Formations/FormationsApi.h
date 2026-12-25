/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

// What the engine asks the formation rule about a unit of a formation move (FRM-006, FRM-A3). They read synced state only and
// are called from single-threaded code: a move's start, and the command AI.

#pragma once

class CUnit;
class float3;

namespace KT1::FormationMoves {

// The unit goes to this goal as a follower: it takes no path of its own, and steers to the place that moves with its leader.
bool FollowsLeader(const CUnit* unit, const float3& goal);

// The unit's present leg of a formation patrol or attack-move ends only when the whole group is in its places there.
bool KeepsLeg(const CUnit* unit);

// Diagnosis (OR10-LEAVE, to be removed): one log line with what KeepsLeg saw, as a queued move is cut short.
void LogLegCut(const CUnit* unit);

// The unit is in its place at the end of a leg of its formation's patrol or attack-move, and mates are not in their places yet.
bool WaitsForFormation(const CUnit* unit);

// The unit's front order is a group's, and its row's turn to set off has not come (MO2b): the order is not begun. The move under way
// is left alone, so a unit that drives goes on along its old way.
bool WaitsForRow(const CUnit* unit);

} // namespace KT1::FormationMoves
