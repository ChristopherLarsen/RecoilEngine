// PARITY-VALUES: regen aura (13-049 / 13-010), values from the original's ACU regen aura enhancements.
#pragma once
#include <algorithm>
#include <string_view>
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Ident/UnitIdent.h"

namespace KT1::Core::Abilities {

// Target tech tiers the aura scales by.
enum class Tech { T1 = 0, T2, T3, T4, SCU, COUNT };

struct RegenFieldDef {
	float radius;          // map units
	float perSecond;       // fraction of the target's max health per second
	float floor;           // hp/s minimum
	float ceiling[(int)Tech::COUNT];   // hp/s maximum by target tech
	float healthMult;      // the target's max health while buffed (no fill)
};

// PARITY:G0-CMD RegenAura: radius 30, 2%/s, floor 3, ceilings T1 10 T2 15 T3 25 T4 40 SCU 30, max health x1.1
inline constexpr RegenFieldDef REGEN_AURA{30.0f, 0.02f, 3.0f, {10.0f, 15.0f, 25.0f, 40.0f, 30.0f}, 1.1f};
// PARITY:G0-CMD AdvancedRegenAura: radius 35, 3.5%/s, floor 15, ceilings T1 20 T2 50 T3 120 T4 240 SCU 140, max health x1.2
inline constexpr RegenFieldDef ADVANCED_REGEN_AURA{35.0f, 0.035f, 15.0f, {20.0f, 50.0f, 120.0f, 240.0f, 140.0f}, 1.2f};

// hp/s the aura gives a target: max(min(perSecond * maxHealth, ceiling[tech]), floor).
// PARITY (Buff.lua BuffRegenFieldCalculate): the original sums the unit's own base regen with the capped aura share and
// floors the TOTAL: max(base + min(raw, ceiling), floor). The engine already heals the base regen, so this returns the
// extra the aura adds: max(min(raw, ceiling), floor - base). With no base regen it is the plain field value.
inline float RegenFromField(const RegenFieldDef& d, float targetMaxHealth, Tech tech, float baseRegen = 0.0f) {
	const float raw = d.perSecond * targetMaxHealth;
	return std::max(std::min(raw, d.ceiling[(int)tech]), d.floor - std::max(baseRegen, 0.0f));
}

// PARITY:G0-CMD the aura's pulse every 51 ticks (frames at 10 Hz), each buff lasting 5 s = 50 frames
inline constexpr int AURA_PERIOD_FRAMES = 51;
inline constexpr int AURA_BUFF_FRAMES = 50;
inline int PulseInterval() { return Rate::Every(AURA_PERIOD_FRAMES / 10.0); }
inline int AuraDuration() { return Rate::Steps(AURA_BUFF_FRAMES / 10.0); }
inline float AuraRadius(const RegenFieldDef& aura, float elmosPerMapUnit) { return aura.radius * elmosPerMapUnit; }

// A fitted field starts on its own first update and restarts when upgraded.
inline bool AuraDue(int frame, int next, int oldGrade, int grade) {
	return grade != 0 && (grade != oldGrade || frame >= next);
}

// The advanced buff replaces a basic one. A second commander may not
// overwrite it with a basic pulse, regardless of unit id or pulse order.
inline bool AuraAccepted(int frame, int advancedUntil, bool advanced) {
	return advanced || frame >= advancedUntil;
}

// PARITY:XSL0001_unit.bp:285,471 UnitCategory, XSL0001_script.lua:90-107: only units of these categories get the buff. The satellite
// (XEA0002: its base makes it), the stations' drones (XEA3204, UEA0003) and the guided missile (DAA0206: TRANSPORTBUILTBY... only) have none of them.
inline bool AuraReaches(const Ident::Unit& is) {
	using enum Ident::Role;
	// the arachnid hive's drone, and DESIGN: the second tier 2 drone, ours alone, which comes from a factory; no drone the rules make
	if (is.Is(Drone)) return is.race != Ident::Race::None && (is.tier == 1 || (is.tier == 2 && is.variant == 2));
	if (is.Helper()) return true;      // PLACEHOLDER: drop pods and the other helpers are reached, unlike the original's
	return !is.In({Orbital, Pod}) && !is.Is(Ident::Domain::Air, Missile);
}

// Tech from a def's tier number (1..3, 4 experimental); an SCU apart. DESIGN: our defs carry no categories (OUTBOX)
inline Tech TechOfTier(float tier, bool scu) {
	if (scu) return Tech::SCU;
	if (tier >= 4.0f) return Tech::T4;
	if (tier >= 3.0f) return Tech::T3;
	if (tier >= 2.0f) return Tech::T2;
	return Tech::T1;
}

// the max health change of a buff now `mult` (1: none) on a target whose max health holds `added` from the last buff;
// `added` becomes the new buff's part
inline float AuraHealthDelta(float maxHealth, float& added, float mult) {
	const float base = maxHealth - added;
	const float now = base * (mult - 1.0f);
	const float delta = now - added;
	added = now;
	return delta;
}

// PARITY:fa-lua Buff.lua MaxHealth: max health = (blueprint + upgrades) x level factor x aura factor, so an upgrade's
// health is scaled by both. `change`: the upgrades' health now less before, unscaled; `added`: the aura's part of
// maxHealth (0: no aura), kept in step. Returns the change of the maximum.
inline float UpgradeHealthDelta(float change, float levelFactor, float maxHealth, float& added) {
	const float base = maxHealth - added;
	const float aura = base > 0 ? maxHealth / base : 1.0f;
	const float leveled = change * levelFactor;
	added += leveled * (aura - 1.0f);
	return leveled * aura;
}

// one frame's regen, never past max health
inline float AuraHealed(float health, float maxHealth, float regenPerSecond, float framesPerSecond) {
	if (health >= maxHealth) return health;
	return std::min(maxHealth, health + regenPerSecond / framesPerSecond);
}

} // namespace KT1::Core::Abilities
