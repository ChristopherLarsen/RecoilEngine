/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: the projectiles in the view (Spring.GetVisibleProjectiles and the per-projectile reads of a widget). Values
// only. No Sim/ include in this header.

#ifndef KT1_HOST_DRAWSHOTS_H
#define KT1_HOST_DRAWSHOTS_H

#include <string>
#include <vector>

#include "System/float3.h"

namespace KT1::DrawShots {

struct Shot {
	float3 pos;
	int weaponDefId = -1;   // -1: none
	int team = -1;
};

// synced weapon projectiles (no pieces) in the view; allyTeam >= 0: only those it sees
void Visible(int allyTeam, std::vector<Shot>& out);
std::string WeaponName(int weaponDefId);                        // "": none
std::string WeaponParam(int weaponDefId, const char* key);      // "": unset

} // namespace KT1::DrawShots

#endif
