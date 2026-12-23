/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: whether a unit may be picked as a patrol or attack-move auto-reclaim target. No engine include.
// DS-000041 (parity: faf-re CUnitPatrolTask.cpp skips a candidate without the RECLAIMABLE category; command units
// and support commands lack it; air pads have it, ECO-019 v4). Our data carries that category as customParams eco_reclaimable = "0"
// (unitdefs_post.lua), while the engine's UnitDef::reclaimable stays true on every roster def.

#ifndef KT1_CORE_ORDERS_AUTO_RECLAIM_H
#define KT1_CORE_ORDERS_AUTO_RECLAIM_H

#include <cstring>

namespace KT1::Core::Orders {

// ecoReclaimable: the def's eco_reclaimable custom parameter, or nullptr when it has none
inline bool AutoReclaimable(bool engineReclaimable, const char* ecoReclaimable) {
	return engineReclaimable && !(ecoReclaimable != nullptr && std::strcmp(ecoReclaimable, "0") == 0);
}

} // namespace KT1::Core::Orders

#endif
