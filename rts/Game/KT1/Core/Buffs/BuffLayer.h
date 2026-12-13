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

// rate of fire: firing speeds up by shortening the reload, so the reload is divided by the summed rate
inline float ApplyReload(float reload, const Sum& s) {
	const float rate = Apply(1.0f, s);
	return rate > 0.0f ? reload / rate : reload;
}

}

#endif
