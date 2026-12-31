/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 check mode (match option kt1stepreads, 0: off): is everything counted that changes what a ground step worked out ahead has read?
// Copies are made before the steps are worked out: of each ground mover its unit, its mover, its path and orders; of each unit and wreck what
// the steps of others read of it; of the ground every map they read. They are compared before the first turn, after every n-th turn (n: the
// option's value) and at the end; a mover's own also as its step is given. The match stays the same: the check only reads.

#ifndef KT1_HOST_STEP_READS_CHECK_H
#define KT1_HOST_STEP_READS_CHECK_H

#include <vector>

class CUnit;

namespace KT1::StepReadsCheck {

void Begin(const std::vector<int>& turns);   // main thread, before WorkOutStep
void LoopStarts();                            // after BeginCrossStep(true)
void BeforeTurn(const CUnit* unit);
void AfterTurn(const CUnit* unit);
void LoopEnds();                              // before BeginCrossStep(false)

}

#endif
