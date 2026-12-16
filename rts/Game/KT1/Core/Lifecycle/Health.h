/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <algorithm>
#include <cmath>
#include <optional>

namespace KT1::Core::Lifecycle {

// SetUnitHealth can deliver all four values together. UnitStunned and
// UnitFinished callbacks must see the new health regardless of Lua key order.
struct HealthUpdate {
	std::optional<float> health, capture, paralyze, build;

	template<class Unit>
	bool Apply(Unit& unit, bool paralyzeOnMaxHealth) const {
		const auto finite = [](std::optional<float> value) { return !value || std::isfinite(*value); };
		if (!finite(health) || !finite(capture) || !finite(paralyze) || !finite(build)) return false;
		if (health) unit.health = std::clamp(*health, 0.0f, unit.maxHealth);
		if (capture) unit.captureProgress = *capture;
		if (paralyze) {
			const float threshold = paralyzeOnMaxHealth ? unit.maxHealth : unit.health;
			unit.paralyzeDamage = std::max(0.0f, *paralyze);
			if (unit.paralyzeDamage > threshold) unit.SetStunned(true);
			else if (*paralyze < 0) unit.SetStunned(false);
		}
		if (build && !unit.isDead) {
			unit.buildProgress = std::clamp(*build, 0.0f, 1.0f);
			if (unit.buildProgress >= 1) unit.FinishedBuilding(false);
			else unit.TurnIntoNanoframe();
		}
		return true;
	}
};

} // namespace KT1::Core::Lifecycle
