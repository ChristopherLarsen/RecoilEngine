/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Move core: group mates on one player order do not shove each other (DS-000029). No engine include.
// Parity (faf-re Sim.cpp DoCollisionsFor, read for reference): one player order to a selection is a single command shared
// by every unit's queue, and two units whose current (head) commands are that same command get no collision impulse
// from each other. Our queues hold copies, so a command carries the issue it came from: one id per player order, the
// frame in the high bits and the order's count within that frame in the low bits; 0 = not from a player group order.

#ifndef KT1_CORE_MOVE_GROUP_ORDER_H
#define KT1_CORE_MOVE_GROUP_ORDER_H

#include <cstdint>

namespace KT1::Core::Move {

inline uint64_t IssueId(int32_t frame, uint32_t countInFrame) {
	return (uint64_t(uint32_t(frame)) << 16) | uint64_t((countInFrame & 0xFFFFu) + 1u);   // never 0
}

// A formation order's batch, answered in a later pass: the upper half of the counts, which no frame's player orders reach
inline uint64_t BatchIssueId(int32_t frame, uint32_t batchInFrame) { return IssueId(frame, 0x8000u + batchInFrame % 0x7FFFu); }

// One script call to several units (Spring.GiveOrderToUnitArray and its kin): as the original's IssueMove, one command to all of them.
// The upper quarter of the lower half, which no frame's player orders reach either
inline uint64_t ScriptIssueId(int32_t frame, uint32_t callInFrame) { return IssueId(frame, 0x4000u + callInFrame % 0x4000u); }

// The order count within a frame: restarts each new frame
inline uint32_t NextCountInFrame(int32_t frame, int32_t lastFrame, uint32_t lastCount) {
	return frame == lastFrame ? lastCount + 1u : 0u;
}

// Two units' head commands are the one shared order: same issue and same command
inline bool SharedHeadOrder(uint64_t issueA, int32_t cmdA, uint64_t issueB, int32_t cmdB) {
	return issueA != 0 && issueA == issueB && cmdA == cmdB;
}

// Two units travel in one formation: no push either, whatever leg of it each is at. A member that leaves to fight has no group (0).
// PARITY: faf-re sim/Sim.cpp:26755, unit/core/Unit.cpp:15416-15427
inline bool FormationMates(int groupA, int groupB) { return groupA != 0 && groupA == groupB; }

} // namespace KT1::Core::Move

#endif
