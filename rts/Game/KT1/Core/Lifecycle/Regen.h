/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <cmath>
#include <optional>
#include <variant>

namespace KT1::Core::Lifecycle {

// Private unit parameters survive save/load. Absence means use the current
// blueprint or enhanced commander rate, while an explicit zero stops healing.
inline constexpr const char* REGEN_KEY = "kt1_regen_rate";

template<class Params>
inline std::optional<float> RegenOverride(const Params& params) {
	const auto it = params.find(REGEN_KEY);
	if (it == params.end()) return {};
	const float* n = std::get_if<float>(&it->second.value);
	if (n == nullptr || !std::isfinite(*n) || *n < 0.0f) return {};
	return *n;
}

inline float SlowRegen(float configured, std::optional<float> rate, float seconds, bool commander) {
	if (!rate) return configured;
	// Commanders apply their rate on the command tick.
	return commander ? 0.0f : *rate * seconds;
}

// DS-000065: self-regeneration runs on every alive, finished unit, stunned or
// not (the original heals in its motion tick with no stun check). Idle heal is
// our own rest rule, so a stunned unit only gets it when it has rested.
inline bool SelfRegenRuns(bool beingBuilt, bool stunned) {
	(void)stunned;
	return !beingBuilt;
}

// One slow update of self-regeneration: returns the new health, capped at max.
inline float RegenStep(float health, float maxHealth, float idleHeal, float slowRegen) {
	if (!(health < maxHealth)) return health;
	const float next = health + idleHeal + slowRegen;
	return next < maxHealth ? next : maxHealth;
}

} // namespace KT1::Core::Lifecycle
