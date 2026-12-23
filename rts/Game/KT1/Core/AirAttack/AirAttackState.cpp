/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: AirAttackState.h, as the gadgets have it.
#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Core/AirAttack/AirAttackState.h"

#include <cmath>

namespace KT1::Core::AirAttack {

float Side(float tx, float tz, float ux, float uz, float vx, float vz) {
	const float cross = (uz - tz) * vx - (ux - tx) * vz;
	return cross < 0 ? -1.0f : 1.0f;
}
Offset RingPoint(float dx, float dz, float radius, float dir, float ahead) {
	const float rho = std::sqrt(dx * dx + dz * dz);
	// right above the target any tangent will do
	const float tx = rho > 1e-3f ? dir * dz / rho : 0.0f, tz = rho > 1e-3f ? -dir * dx / rho : dir;
	const float ox = dx + tx * ahead, oz = dz + tz * ahead, len = std::sqrt(ox * ox + oz * oz);
	return len > 1e-6f ? Offset{ox / len * radius, oz / len * radius} : Offset{radius, 0.0f};
}
float CircleRadius(float range, float draw, bool air, const Values& v) {
	return range * (v.minShare + (v.maxShare - v.minShare) * draw) * (air ? v.airShare : 1.0f);
}
Values BandOf(const CircleDef& d, Values v) {
	if (d.maxShare > 0) {
		v.minShare = d.minShare;
		v.maxShare = d.maxShare;
	}
	return v;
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
