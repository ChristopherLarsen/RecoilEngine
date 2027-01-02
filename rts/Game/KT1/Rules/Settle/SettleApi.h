/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Settle: what other rules ask about units that make their income only while settled. False while the rule is not on.

#ifndef KT1_RULES_SETTLE_API_H
#define KT1_RULES_SETTLE_API_H

#include <cstdint>

namespace KT1::SettleApi {

bool Settles(int32_t def);     // the def makes its income only while settled
bool Settled(int32_t unit);    // the unit is settled now

} // namespace KT1::SettleApi

#endif
