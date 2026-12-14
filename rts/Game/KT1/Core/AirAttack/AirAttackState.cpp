/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: AirAttackState.h, as the gadgets have it.
#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Core/AirAttack/AirAttackState.h"

#include <algorithm>

namespace KT1::Core::AirAttack {

float Side(float tx, float tz, float ux, float uz, float vx, float vz) {
	const float cross = (uz - tz) * vx - (ux - tx) * vz;
	return cross < 0 ? -1.0f : 1.0f;
}
float GoalRadius(float r, float rho, float near) { return std::max(near * r, 2 * r - rho); }   // DESIGN: half as far out as it lags
float CircleRadius(float range, float draw, bool air, const Values& v) {
	return range * (v.minShare + (v.maxShare - v.minShare) * draw) * (air ? v.airShare : 1.0f);
}
float CircleHeight(float base, float draw, const Values& v) { return base * (1 + v.heightShare * (2 * draw - 1)); }
float NextDir(float dir, float draw, bool change) { return change && draw < 0.52f ? -dir : dir; }
CircleMode CircleModeOf(bool hoverOverAttack, bool hasAttack, bool hasFocus) {
	if (hoverOverAttack) return CircleMode::None;
	if (hasFocus) return CircleMode::Work;
	return hasAttack ? CircleMode::Attack : CircleMode::None;
}
float BandRadius(float lo, float hi, float draw) { return lo + (hi - lo) * draw; }
bool Passed(float minD, float d, float trigger) { return minD <= trigger && d > minD; }
float Draw(float random, float mult) { return 1 + (mult - 1) * random; }
bool BomberOn(bool fighterBomber, bool hasTarget, bool airTarget, bool moveOrder) {
	return fighterBomber && hasTarget && !airTarget && !moveOrder;
}
float BomberScale(float base, float mult, bool on) { return on ? base * mult : base; }
bool GivesBack(const Pass& p, int32_t f, int32_t window) { return p.attacked && f - p.lastAt <= window * 2; }   // DESIGN: two windows

} // namespace KT1::Core::AirAttack
