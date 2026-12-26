/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: one leader finds the path of a formation move, the others steer to places that move with it (FRM-006). No engine include.

#include "FormationLeader.h"

#include "Game/KT1/Core/Common/Rate.h"

#include <algorithm>
#include <cmath>

// supcom: synced maths; the same result on every compiler (no fused multiply-add)
#ifdef __GNUC__
#pragma GCC optimize("fp-contract=off")
#endif

namespace KT1::Core::Formations {

bool LeadAim::Due(int32_t leader, Flat at, int32_t frame) const {
	return unit != leader || frame >= checkAt || Dist(at, {x, z}) <= AIM_RENEW * dist;
}

void LeadAim::Take(int32_t leader, Flat at, Flat aim, int32_t frame) {
	unit = leader;
	x = aim.x;
	z = aim.z;
	dist = Dist(at, aim);
	checkAt = frame + Rate::Every(AIM_CHECK_S);
}

void Follower::MovePlace(Flat goal) {
	x = placeSet ? goal.x * PLACE_SMOOTH + x * (1 - PLACE_SMOOTH) : goal.x;
	z = placeSet ? goal.z * PLACE_SMOOTH + z * (1 - PLACE_SMOOTH) : goal.z;
	placeSet = true;
}

void Follower::Turn(Num error, Num share) {
	const Num keep = share * TURN_KEEP_FAR + TURN_KEEP;
	heading = headed ? (1 - keep) * error + heading * keep : 0;
	headed = true;
}

int32_t Follower::Still(Num ux, Num uz, int32_t frame, Num mu) {
	if (!stillSet || Dist({ux, uz}, {roamX, roamZ}) > ROAM_MOVED * mu) {
		roamX = ux;
		roamZ = uz;
		roamAt = frame;
	}
	if (!stillSet || Dist({ux, uz}, {stillX, stillZ}) > STALL_MOVED * mu) {
		stillSet = true;
		stillX = ux;
		stillZ = uz;
		stillAt = frame;
	}
	return frame - stillAt;
}

bool Follower::GivenUp(int32_t frame) const {
	if (!stillSet) return false;
	return frame - std::max(stillAt, foughtAt) >= Rate::Every(WAIT_GIVE_UP_S) || frame - std::max(roamAt, foughtAt) >= Rate::Every(ROAM_GIVE_UP_S);
}

Num Dist(Flat a, Flat b) {
	const Num dx = a.x - b.x, dz = a.z - b.z;
	return std::sqrt(dx * dx + dz * dz);
}

Flat ClampLength(Flat v, Num len) {
	const Num d = Dist(v, {});
	if (d <= len) return v;
	const Num k = len / d;
	return {v.x * k, v.z * k};
}

Flat ClampToMap(Flat p, Flat last) { return {std::clamp(p.x, Num(0), last.x), std::clamp(p.z, Num(0), last.z)}; }

Flat TurnOffset(Flat o, Num s, Num c) { return {o.x * c + o.z * s, o.z * c - o.x * s}; }

bool FormedFacing(Flat unit, Flat formation) {
	if (formation.x == 0 && formation.z == 0) return true;
	return !(unit.x * formation.x + unit.z * formation.z < FORMED_FACING);
}
Num FormedRadius(Num size, Num speed) { return std::max(FORMED_SIZES * size, FORMED_SPEED_S * speed); }

} // namespace KT1::Core::Formations
