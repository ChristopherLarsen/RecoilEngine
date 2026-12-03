/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 MatchFreeze: for native rules.

#ifndef KT1_RULES_MATCHFREEZE_API_H
#define KT1_RULES_MATCHFREEZE_API_H

namespace KT1::MatchFreezeApi {
bool Frozen();   // the match has ended and stands still
bool Freeze();   // the match stops now; false: it had, or the rule is off
}

#endif
