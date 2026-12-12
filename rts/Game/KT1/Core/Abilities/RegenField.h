// PARITY-VALUES: regen aura (13-049 / 13-010), values from the original's ACU regen aura enhancements.
#pragma once
#include <algorithm>

namespace KT1::Core::Abilities {

// Target tech tiers the aura scales by.
enum class Tech { T1 = 0, T2, T3, T4, SCU, COUNT };

struct RegenFieldDef {
	float radius;          // elmos
	float perSecond;       // fraction of the target's max health per second
	float floor;           // hp/s minimum
	float ceiling[(int)Tech::COUNT];   // hp/s maximum by target tech
};

// PARITY:G0-CMD RegenAura: radius 30, 2%/s, floor 3, ceilings T1 10 T2 15 T3 25 T4 40 SCU 30
inline constexpr RegenFieldDef REGEN_AURA{30.0f, 0.02f, 3.0f, {10.0f, 15.0f, 25.0f, 40.0f, 30.0f}};
// PARITY:G0-CMD AdvancedRegenAura: radius 35, 3.5%/s, floor 15, ceilings T1 20 T2 50 T3 120 T4 240 SCU 140
inline constexpr RegenFieldDef ADVANCED_REGEN_AURA{35.0f, 0.035f, 15.0f, {20.0f, 50.0f, 120.0f, 240.0f, 140.0f}};

// hp/s the aura gives a target: max(min(perSecond * maxHealth, ceiling[tech]), floor).
inline float RegenFromField(const RegenFieldDef& d, float targetMaxHealth, Tech tech) {
	const float raw = d.perSecond * targetMaxHealth;
	return std::max(std::min(raw, d.ceiling[(int)tech]), d.floor);
}

} // namespace KT1::Core::Abilities
