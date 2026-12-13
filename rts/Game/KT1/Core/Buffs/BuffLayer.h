/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 buff core (port 13-008): one layer that sums every active buff on a unit per affect kind.
// The original keeps, per unit and affect, an added part and a multiplied part from all its buffs, and applies
// value = (base + add) * mult. Upgrades, veterancy and adjacency each carry their own sums today; this layer is the
// common ground they and the missing kinds (vision, radar, omni, splash, rate of fire) can share.
// Pure: no engine types, no state of its own. Not saved: rebuilt from the buffs, which their owners save.
#ifndef KT1_CORE_BUFFS_BUFF_LAYER_H
#define KT1_CORE_BUFFS_BUFF_LAYER_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace KT1::Core::Buffs {

enum class Affect : uint8_t {
	MaxHealth, Regen, BuildRate, Damage, Range, RateOfFire, Splash, Vision, Radar, Omni, Output, Upkeep, Count
};
constexpr size_t AFFECT_COUNT = static_cast<size_t>(Affect::Count);

struct Buff {
	Affect affect = Affect::MaxHealth;
	float add = 0.0f;    // added to the base
	float mult = 1.0f;   // PARITY: multipliers stack by multiplying (1 = none)
};

struct Sum {
	float add = 0.0f;
	float mult = 1.0f;
};

using Sums = std::array<Sum, AFFECT_COUNT>;

inline Sums Total(std::span<const Buff> buffs) {
	Sums s{};
	for (const Buff& b : buffs) {
		const size_t i = static_cast<size_t>(b.affect);
		if (i >= AFFECT_COUNT) continue;
		s[i].add += b.add;
		s[i].mult *= b.mult;
	}
	return s;
}

// PARITY: (base + add) * mult, never below 0
inline float Apply(float base, const Sum& s) {
	const float v = (base + s.add) * s.mult;
	return v > 0.0f ? v : 0.0f;
}

// rate of fire: the summed value scales the time between shots (PARITY: lua sim/Buff.lua, the weapon's fire rate is
// divided by it), so above 1 fires slower and below 1 faster
inline float ApplyReload(float reload, const Sum& s) {
	return reload * Apply(1.0f, s);
}

// the affect named in data (lower case), else Count
inline Affect AffectNamed(std::string_view n) {
	constexpr std::string_view NAMES[AFFECT_COUNT] = {"max_health", "regen", "build_rate", "damage", "range", "rate_of_fire",
		"splash", "vision", "radar", "omni", "output", "upkeep"};   // DESIGN: data keys
	for (size_t i = 0; i < AFFECT_COUNT; ++i)
		if (NAMES[i] == n) return static_cast<Affect>(i);
	return Affect::Count;
}

inline bool Neutral(const Sum& s) { return s.add == 0.0f && s.mult == 1.0f; }

}

#endif
