/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI: for native rules.

#ifndef KT1_RULES_AI_API_H
#define KT1_RULES_AI_API_H

#include <cstdint>
#include <vector>

namespace KT1::AiApi {
void EnhancementRates(int32_t team, int32_t def, float& rate, float& mass, float& energy);
std::vector<int32_t> Teams();   // the armies the computer opponent plays, ascending
bool Takeover(int32_t team);    // the ai_replacement option: it plays this army from now on; false: option off or it cannot
}

#endif
