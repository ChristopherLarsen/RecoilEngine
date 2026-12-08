/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 MatchEnd: what other native rules ask of the match's state (GG.Mch.Victory).

#ifndef KT1_RULES_MATCHEND_API_H
#define KT1_RULES_MATCHEND_API_H

#include <cstdint>
#include <vector>

namespace KT1::MatchEndApi {
bool Human(int32_t team);          // Victory.IsHuman: a test's override, else an army without an AI
std::vector<int32_t> InPlay();     // ascending
void Note(const char* kind, int32_t frame, int32_t who);   // GG.MatchEvents: the tests' list
bool Ending();                     // Victory.State().endingAt
void PlayerLeft();                 // MCH-002 v6 R7, from the net message: a player has left
}

#endif
