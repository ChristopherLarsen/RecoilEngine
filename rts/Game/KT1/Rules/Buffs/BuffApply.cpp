/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 buff layer on live units (port 13-008). See BuffApply.h.
// PARITY: lua sim/Buff.lua: vision, radar and omni radii and each weapon's damage radius are (blueprint value + add) *
// mult; the weapon's reload is its blueprint reload times the rate-of-fire value; a radius at 0 turns that intel off.

#include "Game/KT1/Rules/Buffs/BuffApply.h"

#include <algorithm>
#include <map>
#include <vector>

#include "Game/KT1/Core/IntelCoverage/CoverageState.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageRule.h"
#include "Sim/Misc/DamageArray.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"

namespace KT1::Rules::Buffs {
namespace {
namespace CB = Core::Buffs;
namespace IC = Core::IntelCoverage;

struct Held {
	std::map<int32_t, std::vector<CB::Buff>> bySource;
	CB::Sums applied{};   // what the unit carries now; neutral: untouched
};
std::map<int32_t, Held> held;   // by unit id; unsaved (see the header)

bool Changed(const CB::Sum& a, const CB::Sum& b) { return a.add != b.add || a.mult != b.mult; }

void Intel(CUnit& u, IC::Kind kind, const CB::Sum& s) {
	IntelCoverage* cov = IntelCoverage::Find();
	if (cov == nullptr) return;
	const float base = cov->state.DefOf(u.unitDef->id).r[kind];   // the def's radius, in coverage units
	cov->SetRadius(u.id, kind, CB::Apply(base, s));
}

void Vision(CUnit& u, const CB::Sum& s) {
	u.realLosRadius = std::clamp(static_cast<int>(CB::Apply(u.unitDef->losRadius, s)), 0, MAX_UNIT_SENSOR_RADIUS);   // KT1 lint: allow direct-write the buff layer owns this while a vision buff is on
	u.ChangeLos(u.realLosRadius, u.realAirLosRadius);
	Intel(u, IC::VISION, s);
}

void Splash(CUnit& u, const CB::Sum& s) {
	for (CWeapon* w : u.weapons) {
		const float base = w->weaponDef->damages.damageAreaOfEffect;
		DynDamageArray* d = DynDamageArray::GetMutable(w->damages);
		d->damageAreaOfEffect = CB::Apply(base, s);   // KT1 lint: allow direct-write the buff layer owns splash
	}
}

void Reload(CUnit& u, const CB::Sum& s) {
	constexpr float LEAST_TICKS = 1.0f;   // DESIGN: a weapon reloads in at least one sim step
	for (CWeapon* w : u.weapons) {
		const float ticks = CB::ApplyReload(w->weaponDef->reload * GAME_SPEED, s);
		w->reloadTime = static_cast<int>(std::max(LEAST_TICKS, ticks));   // KT1 lint: allow direct-write the buff layer owns reload
	}
}
}

void Set(CUnit& u, Source source, std::span<const CB::Buff> buffs) {
	Held& h = held[u.id];
	if (buffs.empty()) h.bySource.erase(source);
	else h.bySource[source].assign(buffs.begin(), buffs.end());
	std::vector<CB::Buff> all;
	for (const auto& [_, list] : h.bySource) all.insert(all.end(), list.begin(), list.end());
	const CB::Sums now = CB::Total(all);
	const auto Of = [](const CB::Sums& s, CB::Affect a) -> const CB::Sum& { return s[static_cast<size_t>(a)]; };
	const auto Moved = [&](CB::Affect a) { return Changed(Of(now, a), Of(h.applied, a)); };
	if (Moved(CB::Affect::Vision)) Vision(u, Of(now, CB::Affect::Vision));
	if (Moved(CB::Affect::Radar)) Intel(u, IC::RADAR, Of(now, CB::Affect::Radar));
	if (Moved(CB::Affect::Omni)) Intel(u, IC::OMNI, Of(now, CB::Affect::Omni));
	if (Moved(CB::Affect::Splash)) Splash(u, Of(now, CB::Affect::Splash));
	if (Moved(CB::Affect::RateOfFire)) Reload(u, Of(now, CB::Affect::RateOfFire));
	h.applied = now;
	if (h.bySource.empty()) held.erase(u.id);
}

void Forget(int32_t unit) { held.erase(unit); }

}
