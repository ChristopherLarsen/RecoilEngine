/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 UnitFx: the emitter key's rules (LUA-FREE D03; U.DamageState, U.Distance and U.SizeMul).

#include "Game/KT1/Draw/UnitFx/EmitterKey.h"

#include <algorithm>
#include <cmath>

#include "Game/KT1/Draw/UnitFx/UnitFxConfig.h"

namespace KT1::UnitFx {

HealthBand HealthBandOf(const UnitFxConfig& c, float health, float maxHealth, float build) {
	if (maxHealth <= 0.0f || build < 1.0f) return HealthBand::None;
	const float share = health / maxHealth;
	if (share <= 0.0f) return HealthBand::None;
	if (share < c.heavy_share) return HealthBand::Heavy;
	if (share < c.medium_share) return HealthBand::Medium;
	return share < c.light_share ? HealthBand::Light : HealthBand::None;
}

DetailBand DetailOf(const UnitFxConfig& c, float dist, bool icon, bool fullOpen, bool anyOpen) {
	if (icon || !anyOpen || dist > c.mid_dist) return DetailBand::None;
	if (dist > c.near_dist || !fullOpen) return DetailBand::Half;
	return DetailBand::Full;
}

float SizeFactor(const UnitFxConfig& c, float radius) {
	const float root = std::sqrt(std::max(radius, 1.0f) / c.size_ref);
	return std::max(c.size_min, std::min(c.size_max, root));
}

} // namespace KT1::UnitFx
