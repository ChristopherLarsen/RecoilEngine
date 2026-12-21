/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 buff core (port 13-008): one layer that sums every active buff on a unit per affect kind.
// The original keeps, per unit and affect, an added part and a multiplied part from all its buffs, and applies
// value = (base + add) * mult. Upgrades, veterancy and adjacency each carry their own sums today; this layer is the
// common ground they and the missing kinds (vision, radar, omni, splash, rate of fire) can share.
// Pure: no engine types, no state of its own. Not saved: rebuilt from the buffs, which their owners save.
#ifndef KT1_CORE_BUFFS_BUFF_LAYER_H
#define KT1_CORE_BUFFS_BUFF_LAYER_H

#include <array>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace KT1::Core::Buffs {

enum class Affect : uint8_t {
	MaxHealth, Regen, BuildRate, Damage, Range, RateOfFire, Splash, Vision, Radar, Omni, Output, Upkeep, Sonar, Count
};
constexpr size_t AFFECT_COUNT = static_cast<size_t>(Affect::Count);

struct Buff {
	Affect affect = Affect::MaxHealth;
	float add = 0.0f;    // added to the base
	float mult = 1.0f;   // PARITY: multipliers stack by multiplying (1 = none)
	int32_t weapon = 0;  // damage, range, splash, rate of fire: only this weapon, from 1 (0: every weapon)
};

struct Sum {
	float add = 0.0f;
	float mult = 1.0f;
};

using Sums = std::array<Sum, AFFECT_COUNT>;

// weapon: the sums for that weapon, from 1, with the buffs meant for it alone; 0: the unit's own, without those
inline Sums Total(std::span<const Buff> buffs, int32_t weapon = 0) {
	Sums s{};
	for (const Buff& b : buffs) {
		const size_t i = static_cast<size_t>(b.affect);
		if (i >= AFFECT_COUNT || (b.weapon != 0 && b.weapon != weapon)) continue;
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
		"splash", "vision", "radar", "omni", "output", "upkeep", "sonar"};   // DESIGN: data keys (sonar: the torpedo upgrade, cmd-torp-field)
	for (size_t i = 0; i < AFFECT_COUNT; ++i)
		if (NAMES[i] == n) return static_cast<Affect>(i);
	return Affect::Count;
}

// damage: the same, rounded down (PARITY: lua sim/Buff.lua floors the damage value)
inline float ApplyDamage(float base, const Sum& s) { return std::floor(Apply(base, s)); }

// a buff a weapon gives its unit when it fires, for a time
struct TimedBuff {
	Buff buff;
	int32_t frames = 1;
};

// DESIGN: a weapon def's customParams on_fire_buff: entries split by ';', each "<affect> <add> <mult> <seconds>"
// (affect named as in AffectNamed); an entry that does not read is dropped. Sim steps per second: GAME_SPEED (30).
inline std::vector<TimedBuff> ParseOnFire(const std::string& text, int stepsPerSecond = 30) {
	std::vector<TimedBuff> out;
	if (stepsPerSecond <= 0) return out;
	size_t from = 0;
	while (from <= text.size()) {
		size_t to = text.find(';', from);
		if (to == std::string::npos) to = text.size();
		const std::string entry = text.substr(from, to - from);
		from = to + 1;
		const char* p = entry.c_str();
		const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
		while (space(*p)) ++p;
		const char* nameEnd = p;
		while (*nameEnd != '\0' && !space(*nameEnd)) ++nameEnd;
		const Affect a = AffectNamed(std::string_view(p, static_cast<size_t>(nameEnd - p)));
		if (a == Affect::Count) continue;
		char* e = nullptr;
		const float add = std::strtof(nameEnd, &e);
		if (e == nameEnd || !space(*e) || !std::isfinite(add)) continue;
		const char* q = e;
		const float mult = std::strtof(q, &e);
		if (e == q || !space(*e) || !std::isfinite(mult)) continue;
		q = e;
		const float seconds = std::strtof(q, &e);
		if (e == q || !(seconds > 0.0f)) continue;
		while (space(*e)) ++e;
		const float frames = seconds * static_cast<float>(stepsPerSecond);
		if (*e != '\0' || !std::isfinite(frames) || frames >= static_cast<float>(INT32_MAX)) continue;
		out.push_back({{a, add, mult}, std::max(1, static_cast<int>(std::lround(frames)))});
	}
	return out;
}

inline bool Neutral(const Sum& s) { return s.add == 0.0f && s.mult == 1.0f; }

// DS-000067: whether a stat the buff layer alone owns (vision, radar, omni, splash, reload) must be written again.
// The layer's held state is unsaved, so after a load it starts neutral while the unit keeps the saved buffed values;
// the first recompute of a fresh state therefore re-derives every such stat from the def. PARITY: lua sim/Buff.lua
// recomputes the value from the blueprint and the remaining buffs on every apply and remove.
inline bool MustWrite(bool fresh, const Sum& now, const Sum& applied) {
	return fresh || now.add != applied.add || now.mult != applied.mult;
}

}

#endif
