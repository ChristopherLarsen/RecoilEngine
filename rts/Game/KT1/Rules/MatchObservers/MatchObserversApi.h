/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 MatchObservers: for other native rules.

#ifndef KT1_RULES_MATCHOBSERVERS_API_H
#define KT1_RULES_MATCHOBSERVERS_API_H

#include <cstdint>

namespace KT1::MatchObserversApi {
bool DefeatViewAllowed();             // 15-099: the match permits full observation after defeat
void Defeated(int32_t team, int32_t f);   // R2: its players become observers
void PlayerAdded(int32_t player);         // R5: a participant added after the start
void PlayerRemoved(int32_t player);
}

#endif
