/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Abilities: for other native rules (11-130).

#ifndef KT1_RULES_ABILITIES_API_H
#define KT1_RULES_ABILITIES_API_H

#include <cstdint>

namespace KT1 {

struct SimContext;

namespace AbilitiesApi {
// 11-130: the unit's layer approach range, elmos (the torpedo's while submerged with it fitted, else the guns');
// 0: none (system off, a non-commander upgraded unit, or no such unit)
float ApproachRangeOf(const SimContext& context, int32_t unit);
} // namespace AbilitiesApi

} // namespace KT1

#endif
