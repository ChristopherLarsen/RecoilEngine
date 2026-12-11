/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core: beam versus projectile (07-077; since SupCom patch 3652 a beam that touches a
// projectile destroys it at once). Engine-free: the beam owner passes the facts in. Lengths in elmos.

#ifndef KT1_CORE_PROJECTILES_BEAMHIT_H
#define KT1_CORE_PROJECTILES_BEAMHIT_H

#include <algorithm>
#include <cmath>

#include "Game/KT1/Core/Projectiles/ProjectileMath.h"

namespace KT1::Core::Projectiles {

// the distance along the segment from a towards dir (its length len; dir need not be unit) to the first
// contact with the sphere at c of radius r, or -1 for a miss (behind a, past len, or too far to the side);
// 0 when a already stands inside the sphere
inline float SegmentSphereDist(V3 a, V3 dir, float len, V3 c, float r) {
	const float dl = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
	if (!(dl > 0.0f) || !(len >= 0.0f)) return -1.0f;
	const float ux = dir.x / dl, uy = dir.y / dl, uz = dir.z / dl;
	const float ox = c.x - a.x, oy = c.y - a.y, oz = c.z - a.z;
	const float tca = ox * ux + oy * uy + oz * uz;                       // the centre's place along the beam
	const float d2 = std::max(0.0f, ox * ox + oy * oy + oz * oz - tca * tca);   // its squared side distance
	if (d2 > r * r) return -1.0f;
	const float thc = std::sqrt(r * r - d2);                             // half the chord through the centre
	if (tca + thc < 0.0f || tca - thc > len) return -1.0f;
	return std::max(0.0f, tca - thc);
}

// may this beam hit that projectile (07-077 rules, after the projectile's own collision check):
// a beam from the projectile's own army never hits it; a missile-class projectile (missile, strategic
// missile, torpedo) only a defense-category beam whose current target is exactly that projectile; any
// other projectile unless it ignores allies and the beam is an ally's
inline bool BeamMayHit(bool sameArmy, bool isMissileClass, bool beamIsDefense, bool targetsThis,
		bool ignoresAllies, bool beamIsAlly) {
	if (sameArmy) return false;
	if (isMissileClass) return beamIsDefense && targetsThis;
	return !(ignoresAllies && beamIsAlly);
}

} // namespace KT1::Core::Projectiles

#endif
