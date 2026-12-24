/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// DS-000086 (PARITY:faf-re Unit::SetPaused): pause is a per-unit flag in the original, so a queue edit never clears it. Ours
// is a CMD_WAIT at the queue front; a non-Shift order on a mobile builder flushes the queue and so must put it back.
// A factory keeps its own pause (its production queue inserts after the wait). A Stop and the wait toggle itself are not edits.
#ifndef KT1_CORE_ORDERS_PAUSE_KEEP_H
#define KT1_CORE_ORDERS_PAUSE_KEEP_H

namespace KT1::Core::Orders {

inline bool KeepsPauseOnFlush(bool mobileBuilder, bool frontWait, int cmd, int waitCmd, int stopCmd) {
	return mobileBuilder && frontWait && cmd != waitCmd && cmd != stopCmd;
}

// DS-000202 (PARITY:faf-re CUnitMobileBuildTask, CUnitRepairTask, CUnitReclaimTask): only work reads the pause flag. A movement
// order goes on, and a builder walks to its job and waits there in build range without working. The reclaim of a unit is the
// one work that goes on: the source holds only the reclaim of a prop (CUnitReclaimTask.cpp:698-726).
inline bool RunsWhilePaused(bool movement, bool work, bool outOfRange, bool unitReclaim = false) {
	return movement || unitReclaim || (work && outOfRange);
}

// the order a queue is on: the one behind a plain pause, which holds the work and does not end the order. nullptr: none
template<class Queue, class Pause>
auto OrderBehindPause(const Queue& queue, Pause isPause) -> decltype(&queue[0]) {
	if (queue.empty()) return nullptr;
	if (!isPause(queue[0])) return &queue[0];
	return queue.size() > 1 ? &queue[1] : nullptr;
}

} // namespace KT1::Core::Orders

#endif
