/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core: giant and carrier roles, platoon target picks (ports 14-051, 14-052).

#include "Game/KT1/Core/AI/AiRoles.h"

namespace KT1::Core::AI::Roles {

GiantAct ActFor(Giant g)
{
	switch (g) {
		case Giant::Carrier: case Giant::MobileFactory: return GiantAct::BuildAndHold;
		case Giant::Saucer: return GiantAct::HuntStructure;
		default: return GiantAct::Assault;
	}
}

int PickTarget(Platoon p, float x, float z, const std::vector<Thing>& things, const PlatoonValues& v)
{
	int best = -1;
	float bestW = 0, bestD = 0;
	for (const Thing& t : things) {
		const float dx = t.x - x, dz = t.z - z, d2 = dx * dx + dz * dz;
		float w = 0;
		switch (p) {
			case Platoon::Reclaim:
				if (t.structure || t.enemy || t.mass < v.reclaimMinMass || d2 > v.reclaimReach * v.reclaimReach) continue;
				// 14-052: reclaim the closest worthwhile object first.
				break;
			case Platoon::Capture:
				if (!t.enemy || !t.structure || t.health > v.captureMaxHealth) continue;
				w = t.mass; break;
			case Platoon::Hunt:
				if (!t.enemy) continue;
				w = t.mass; break;
			case Platoon::TacticalMissile:
				if (!t.enemy || !t.structure || t.shielded || d2 > v.missileReach * v.missileReach) continue;
				w = t.mass; break;
			case Platoon::Guard:
				if (t.enemy || t.id < 0) continue;
				w = t.mass; break;
		}
		if (best < 0 || w > bestW || (w == bestW && (d2 < bestD || (d2 == bestD && t.id < best)))) {
			best = t.id; bestW = w; bestD = d2;
		}
	}
	return best;
}

} // namespace KT1::Core::AI::Roles
