/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 MatchOptions: for native rules.

#ifndef KT1_RULES_MATCH_OPTIONS_API_H
#define KT1_RULES_MATCH_OPTIONS_API_H

#include <cstdint>

namespace KT1::MatchOptionsApi {
bool Restricted(int32_t def);   // GG.Options.restricted[def]
void StartExtra(float& mass, float& energy);   // GG.Options.startExtra; none: 0, 0
}

#endif
