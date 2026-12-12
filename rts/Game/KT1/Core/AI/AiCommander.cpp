/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core: the AI command unit's behaviour (port 14-050). No engine include.

#include "Game/KT1/Core/AI/AiCommander.h"

namespace KT1::Core::AI::Commander {

namespace {
float Dist2(float ax, float az, float bx, float bz) { const float dx = ax - bx, dz = az - bz; return dx * dx + dz * dz; }
}

Prey PreyOf(bool giant, int tier, bool mobile, bool artillery)
{
	if (giant) return Prey::Giant;
	if (!mobile) return Prey::Other;
	if (tier >= 3) return artillery ? Prey::T3Artillery : Prey::T3Mobile;
	if (tier == 2) return artillery ? Prey::T2Artillery : Prey::T2Mobile;
	return artillery ? Prey::T1Artillery : Prey::T1Mobile;
}

int PickTarget(const Input& in, const Values&, float defenceRadius)
{
	const float r2 = defenceRadius * defenceRadius;
	int best = -1;
	Prey bestPrey = Prey::None;
	float bestD = 0;
	for (const Seen& e : in.enemies) {
		if (!e.land || e.scout) continue;
		const float d = Dist2(e.x, e.z, in.homeX, in.homeZ);
		if (d > r2) continue;
		const bool better = best < 0 || e.prey < bestPrey || (e.prey == bestPrey && (d < bestD || (d == bestD && e.unit < best)));
		if (better) { best = e.unit; bestPrey = e.prey; bestD = d; }
	}
	return best;
}

Decision Decide(const Input& in, const Values& v)
{
	Decision out;
	const float away2 = Dist2(in.x, in.z, in.homeX, in.homeZ);

	// run: badly hurt and swarmed, to the nearest defence
	if (in.health < v.runHealth && (in.airNear > v.runCount || in.landNear > v.runCount || in.giantNear) && in.hasRunSpot &&
	    Dist2(in.x, in.z, in.runX, in.runZ) >= v.minRunStep * v.minRunStep) {
		out.act = Act::Retreat; out.x = in.runX; out.z = in.runZ;
		return out;
	}

	const float defence = in.shotRange + v.reachMargin;
	if (!in.upgrading && in.time >= v.openSeconds && away2 <= defence * defence) {
		const int target = PickTarget(in, v, defence);
		if (target >= 0) {
			bool refuse = false;
			if (away2 > v.coreRadius * v.coreRadius)
				refuse = in.enemyStrength >= in.ownStrength + in.selfStrength / v.strengthShare;
			if (in.fighting && in.health < v.stopFightHealth && away2 > v.stopFightAway * v.stopFightAway) {
				out.act = Act::StopFight; out.x = in.homeX; out.z = in.homeZ;
				return out;
			}
			if (!refuse) {
				out.target = target;
				out.act = in.energy >= in.shotEnergy ? Act::Shoot : Act::Charge;
				for (const Seen& e : in.enemies) if (e.unit == target) { out.x = e.x; out.z = e.z; }
				return out;
			}
		}
	}

	if (away2 > v.homeRadius * v.homeRadius) {
		out.act = Act::Return; out.x = in.homeX; out.z = in.homeZ;
	}
	return out;
}

} // namespace KT1::Core::AI::Commander
