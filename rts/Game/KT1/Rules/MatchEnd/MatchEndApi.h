/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 MatchEnd: what other native rules ask of the match's state (GG.Mch.Victory).

#ifndef KT1_RULES_MATCHEND_API_H
#define KT1_RULES_MATCHEND_API_H

#include <cstdint>
#include <vector>

namespace KT1::MatchEndApi {
bool Human(int32_t team);          // Victory.IsHuman: a test's override, else an army without an AI
bool Computer(int32_t team);       // DS-000059: a lobby AI or an army the computer took over
std::vector<int32_t> InPlay();     // ascending
void Note(const char* kind, int32_t frame, int32_t who);   // GG.MatchEvents: the tests' list
bool Ending();                     // Victory.State().endingAt
void PlayerLeft(uint8_t reason);   // MCH-002 v6 R7: preserve the server's departure reason
void Resigned(int32_t team);       // RR-2: the army is out at the next check, as by its own resignation
}

#endif
