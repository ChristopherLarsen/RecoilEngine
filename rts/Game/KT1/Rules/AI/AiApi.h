/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI: for native rules.

#ifndef KT1_RULES_AI_API_H
#define KT1_RULES_AI_API_H

#include <cstdint>
#include <vector>

namespace KT1::AiApi {
std::vector<int32_t> Teams();   // the armies the computer opponent plays, ascending
}

#endif
