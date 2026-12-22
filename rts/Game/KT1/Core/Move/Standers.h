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

// The stuck count at a slow update. The old rule steps down by one when the unit gets on; restOnly is the original's: a unit
// that moves at all is not stuck, and its count starts again.
inline constexpr int NextStuckCount(int count, bool idling, bool moving, int limit, bool restOnly)
{
	if (restOnly && moving)
		return 0;
	if (idling)
		return (count + 1 < limit) ? count + 1 : limit;
	return (count > 0) ? count - 1 : 0;
}

} // namespace KT1::Core::Move

#endif
