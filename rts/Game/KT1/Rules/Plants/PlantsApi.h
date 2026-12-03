/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Plants: the contacts, for native rules.

#ifndef KT1_RULES_PLANTS_API_H
#define KT1_RULES_PLANTS_API_H

#include <cstdint>
#include <vector>

namespace KT1::PlantsApi {
bool Active();
std::vector<int32_t> TakeTrees();   // unit, feature, ... since the last take (Spring.KT1.Plants.Events(1))
std::vector<int32_t> TakePlants();  // the plant probe's: PlantFall's
}

#endif
