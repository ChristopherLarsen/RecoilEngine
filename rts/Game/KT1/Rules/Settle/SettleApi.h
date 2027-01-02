/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Settle: what other rules ask about units that make their income only while settled. False while the rule is not on.

#ifndef KT1_RULES_SETTLE_API_H
#define KT1_RULES_SETTLE_API_H

#include <cstdint>

class CUnit;

namespace KT1::SettleApi {

bool Settles(int32_t def);     // the def makes its income only while settled
bool Settled(int32_t unit);    // the unit is settled now
bool Held(int32_t unit);       // a move has started and its body is not up yet: it may not drive or turn
void MoveStarts(CUnit& unit);  // a move starts: its body not up, it is held from now on (an order may come after the rule's turn in the step)
float RiseSeconds(int32_t def);   // the time its body takes up again

} // namespace KT1::SettleApi

#endif
