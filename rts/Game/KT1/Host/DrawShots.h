/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: the projectiles in the view (Spring.GetVisibleProjectiles and the per-projectile reads of a widget). Values
// only. No Sim/ include in this header.

#ifndef KT1_HOST_DRAWSHOTS_H
#define KT1_HOST_DRAWSHOTS_H

#include <cstdint>
#include <string>
#include <vector>

#include "System/float3.h"

namespace KT1::DrawShots {

struct Shot {
	float3 pos;
	int weaponDefId = -1;   // -1: none
	int team = -1;
	int id = -1;
	float3 dir;             // the way it flies, any length
	bool beam = false;      // hit at once: a line from -> to, pos and dir mean nothing
	float3 from, to;        // from: also where any other shot started
	uint64_t gun = 0;       // a beam's owner and mount
};

struct Flying {
	int id = -1, weaponDefId = -1;
	float3 pos, vel;        // elmos, elmos a step
	float gravity = 0.0f;   // elmos a step squared, downward below 0
};
struct WeaponFacts {
	bool cannon = false;
	float range = 0.0f;
};

// synced weapon projectiles anywhere on the map that a widget of the ally team may read: its side's or in its sight; < 0: all
void Readable(int allyTeam, std::vector<Flying>& out);
std::vector<int> UnitWeapons(int unitDefId);                    // the weapon def ids of the unit's mounts
WeaponFacts Facts(int weaponDefId);

// synced weapon projectiles (no pieces) in the view, or (wholeMap) anywhere; allyTeam >= 0: only its side's and those it sees
void Visible(int allyTeam, float fraction, std::vector<Shot>& out, bool wholeMap = false);
std::string WeaponType(int weaponDefId);                        // "": none
std::string WeaponName(int weaponDefId);                        // "": none
std::string WeaponParam(int weaponDefId, const char* key);      // "": unset

} // namespace KT1::DrawShots

#endif
