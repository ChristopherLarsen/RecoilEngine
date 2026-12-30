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

// The unit is in its place at the end of a leg of its formation's patrol or attack-move, and mates are not in their places yet.
bool WaitsForFormation(const CUnit* unit);

// The unit's formation move is over: the whole group is within reach of its places, though the unit may be short of its own. True ends
// the unit's part in the formation, so the caller must finish the order.
bool EndsWithFormation(const CUnit* unit);

// The unit's front order is a group's, and its row's turn to set off has not come (MO2b): the order is not begun. The move under way
// is left alone, so a unit that drives goes on along its old way.
bool WaitsForRow(const CUnit* unit);

// An order has just replaced this unit's queue (CCommandAI::GiveAllowedCommand): with kt1orderspread, one that a player or the computer
// player chose also takes the unit out of the group orders that still wait their turn.
void QueueReplaced(int unit);

} // namespace KT1::FormationMoves
