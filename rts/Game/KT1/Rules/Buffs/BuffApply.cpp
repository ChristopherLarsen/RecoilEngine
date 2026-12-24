/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 buff layer on live units (port 13-008, 06-081). See BuffApply.h.
// PARITY: lua sim/Buff.lua: vision, radar and omni radii and each weapon's damage radius are (blueprint value + add) *
// mult; the weapon's reload is its blueprint reload times the rate-of-fire value; a radius at 0 turns that intel off.
// Damage is the blueprint damage with the same formula, rounded down, on every weapon but the death weapons; range is
// the blueprint max radius with it. lua weapon.lua DoOnFireBuffs: a weapon's on-fire buffs go on its unit each time it
// fires, timed. PARITY: a deputy's gun upgrades (more range, damage or damage radius) change its main gun alone, so a
// buff may name one weapon.

#include "Game/KT1/Rules/Buffs/BuffApply.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Core/IntelCoverage/CoverageState.h"
#include "Game/KT1/Core/UnitScript/Shots.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageRule.h"
#include "Game/KT1/Rules/UnitScript/ChargedWeapon.h"
#include "Sim/Misc/DamageArray.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"

namespace KT1::Rules::Buffs {
namespace {
namespace CB = Core::Buffs;
namespace IC = Core::IntelCoverage;

struct Base {   // what the command upgrades set on one weapon
	float damage = -1.0f;   // below 0: the def's
	float range = -1.0f;    // below 0: the def's
};
struct Timed {
	std::pair<int32_t, size_t> key;   // definition id and entry, independent of list length
	CB::Buff buff;
	int64_t expires = 0;   // frame
};
struct Held {
	std::map<int32_t, std::vector<CB::Buff>> bySource;
	std::map<size_t, Base> strength;
	std::vector<Timed> timed;
	CB::Sums applied{};   // what the unit carries now; neutral: untouched
	std::vector<CB::Sums> guns;   // the same per weapon: damage, range, splash, rate of fire
	bool fresh = true;    // not recomputed yet: the unit may carry values from before a load (DS-000067)
	bool freshGuns = true;   // the same for damage and range, until the upgrades hand their list
};
std::map<int32_t, Held> held;   // by unit id; unsaved (see the header)
std::map<int32_t, std::vector<CB::TimedBuff>> onFireOf;   // by weapon def id: parsed once

const CB::Sum& Of(const CB::Sums& s, CB::Affect a) { return s[static_cast<size_t>(a)]; }

void Intel(CUnit& u, IC::Kind kind, const CB::Sum& s) {
	IntelCoverage* cov = IntelCoverage::Find();
	if (cov == nullptr) return;
	const float base = cov->state.DefOf(u.unitDef->id).r[kind];   // the def's radius, in coverage units
	cov->SetRadius(u.id, kind, CB::Apply(base, s));
}

void Vision(CUnit& u, const CB::Sum& s) {
	// Additive bonuses are expressed in map units. Coverage applies them once
	// before converting the result to engine units and updating the fog.
	if (IntelCoverage::Find() != nullptr) return Intel(u, IC::VISION, s);
	u.realLosRadius = std::clamp(static_cast<int>(CB::Apply(u.unitDef->losRadius, s)), 0, MAX_UNIT_SENSOR_RADIUS);   // KT1 lint: allow direct-write the buff layer owns this while a vision buff is on
	u.ChangeLos(u.realLosRadius, u.realAirLosRadius);
}

void Splash(CWeapon& w, const CB::Sum& s) {
	const float base = w.weaponDef->damages.damageAreaOfEffect;
	DynDamageArray* d = DynDamageArray::GetMutable(w.damages);
	d->damageAreaOfEffect = CB::Apply(base, s);   // KT1 lint: allow direct-write the buff layer owns splash
}

void Reload(CWeapon& w, const CB::Sum& s) {
	// pr-roster-16: the upgrade shortens the period, and the muzzle charge inside it keeps its length (T0-LAND-CMD-Z's gun)
	if (const int frames = KT1::Rules::UnitScript::ChargedReloadOf(*w.weaponDef, CB::ApplyReload(1.0f, s)); frames > 0) {
		w.reloadTime = frames;   // KT1 lint: allow direct-write the buff layer owns reload
		return;
	}
	const float ticks = CB::ApplyReload(w.weaponDef->reload * GAME_SPEED, s);
	w.reloadTime = KT1::Core::UnitScript::PeriodFrames(ticks, w.weaponDef->customParams.contains("fire_period"), GAME_SPEED);   // KT1 lint: allow direct-write the buff layer owns reload
}

// PARITY: lua sim/Buff.lua skips the weapons labelled DeathWeapon and DeathImpact
bool IsDeathWeapon(const CWeapon& w) {
	std::string n = w.weaponDef->name;
	std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return n.find("death") != std::string::npos;
}

void Damage(CWeapon& w, const Base* b, const CB::Sum& s) {
	if (IsDeathWeapon(w)) return;
	DynDamageArray* d = DynDamageArray::GetMutable(w.damages);
	for (int i = 0; i < d->GetNumTypes(); ++i) {
		const float base = b != nullptr && b->damage >= 0.0f ? b->damage : w.weaponDef->damages.Get(i);
		d->Set(i, CB::Neutral(s) ? base : CB::ApplyDamage(base, s));
	}
}

void Range(CWeapon& w, const Base* b, const CB::Sum& s) {
	const float base = b != nullptr && b->range >= 0.0f ? b->range : w.weaponDef->range;
	w.UpdateRange(CB::Neutral(s) ? base : CB::Apply(base, s));
}

const Base* BaseOf(const Held& h, size_t weapon) {
	const auto it = h.strength.find(weapon);
	return it == h.strength.end() ? nullptr : &it->second;
}

bool Idle(const Held& h) { return h.bySource.empty() && h.strength.empty() && h.timed.empty(); }

// The unit's reach for its orders (approach, auto-attack) follows its weapons, as the weapon loader sets it. The command
// upgrades set their own (Abilities::DoEffects).
void Reach(CUnit& u) {
	float reach = 0.0f;
	for (const CWeapon* w : u.weapons)
		if (!w->weaponDef->kt1StoredMissile) reach = std::max(reach, w->range);   // a stored missile's range
	u.maxRange = reach;   // KT1 lint: allow direct-write the buff layer moved the ranges
}

void Recompute(CUnit& u, Held& h, bool upgrades) {
	std::vector<CB::Buff> all;
	for (const auto& [_, list] : h.bySource) all.insert(all.end(), list.begin(), list.end());
	const CB::Sums now = CB::Total(all);
	const auto Owned = [&](CB::Affect a) { return CB::MustWrite(h.fresh, Of(now, a), Of(h.applied, a)); };   // layer-only stats
	if (Owned(CB::Affect::Vision)) Vision(u, Of(now, CB::Affect::Vision));
	if (Owned(CB::Affect::Radar)) Intel(u, IC::RADAR, Of(now, CB::Affect::Radar));
	if (Owned(CB::Affect::Omni)) Intel(u, IC::OMNI, Of(now, CB::Affect::Omni));
	if (Owned(CB::Affect::Sonar)) Intel(u, IC::SONAR, Of(now, CB::Affect::Sonar));
	h.guns.resize(u.weapons.size());
	const bool freshGuns = h.freshGuns && upgrades;
	bool ranged = false;
	for (size_t i = 0; i < u.weapons.size(); ++i) {
		CWeapon& w = *u.weapons[i];
		const CB::Sums gun = CB::Total(all, static_cast<int32_t>(i) + 1);
		const auto Moved = [&](CB::Affect a, bool fresh) { return CB::MustWrite(fresh, Of(gun, a), Of(h.guns[i], a)); };
		if (Moved(CB::Affect::Splash, h.fresh)) Splash(w, Of(gun, CB::Affect::Splash));
		if (Moved(CB::Affect::RateOfFire, h.fresh)) Reload(w, Of(gun, CB::Affect::RateOfFire));
		if (Moved(CB::Affect::Damage, freshGuns)) Damage(w, BaseOf(h, i), Of(gun, CB::Affect::Damage));
		if (Moved(CB::Affect::Range, freshGuns)) { Range(w, BaseOf(h, i), Of(gun, CB::Affect::Range)); ranged = true; }
		h.guns[i] = gun;
	}
	if (ranged && h.strength.empty()) Reach(u);
	h.fresh = false;
	if (upgrades) h.freshGuns = false;
	h.applied = now;
}

void Finish(CUnit& u, Held& h, bool upgrades = false) {
	Recompute(u, h, upgrades);
	if (Idle(h)) held.erase(u.id);
}

const std::vector<CB::TimedBuff>& OnFireBuffs(const CWeapon& w) {
	const auto it = onFireOf.find(w.weaponDef->id);
	if (it != onFireOf.end()) return it->second;
	const auto p = w.weaponDef->customParams.find("on_fire_buff");
	return onFireOf[w.weaponDef->id] = CB::ParseOnFire(p == w.weaponDef->customParams.end() ? std::string() : p->second, GAME_SPEED);
}
}

void Reset() {
	held.clear();
	onFireOf.clear();
}

void Set(CUnit& u, Source source, std::span<const CB::Buff> buffs) {
	Held& h = held[u.id];
	if (buffs.empty()) h.bySource.erase(source);
	else h.bySource[source].assign(buffs.begin(), buffs.end());
	Finish(u, h, source == UPGRADES);
}

void Strength(CUnit& u, size_t weapon, float damage, float range) {
	if (weapon >= u.weapons.size()) return;
	Held& h = held[u.id];
	Base& b = h.strength[weapon];
	if (damage >= 0.0f) b.damage = damage;
	b.range = range;
	CWeapon& w = *u.weapons[weapon];
	const CB::Sums gun = weapon < h.guns.size() ? h.guns[weapon] : CB::Sums{};
	if (damage >= 0.0f) Damage(w, &b, Of(gun, CB::Affect::Damage));
	Range(w, &b, Of(gun, CB::Affect::Range));   // the upgrades always set the range, as before the layer
}

void OnFire(CUnit& u, const CWeapon& w) {
	const std::vector<CB::TimedBuff>& list = OnFireBuffs(w);
	if (list.empty()) return;
	Held& h = held[u.id];
	for (size_t i = 0; i < list.size(); ++i) {
		const std::pair<int32_t, size_t> key{w.weaponDef->id, i};
		const int64_t expires = static_cast<int64_t>(gs->frameNum) + list[i].frames;
		const auto it = std::find_if(h.timed.begin(), h.timed.end(), [key](const Timed& t) { return t.key == key; });
		if (it != h.timed.end()) it->expires = expires;   // refresh, not stack
		else h.timed.push_back({key, list[i].buff, expires});
	}
	std::vector<CB::Buff> on;
	for (const Timed& t : h.timed) on.push_back(t.buff);
	h.bySource[ON_FIRE] = std::move(on);
	Finish(u, h);
}

void Frame(int32_t frame) {
	std::vector<int32_t> due;
	for (const auto& [id, h] : held)
		for (const Timed& t : h.timed)
			if (t.expires <= frame) { due.push_back(id); break; }
	for (const int32_t id : due) {
		CUnit* u = unitHandler.GetUnit(id);
		Held& h = held[id];
		std::erase_if(h.timed, [frame](const Timed& t) { return t.expires <= frame; });
		std::vector<CB::Buff> on;
		for (const Timed& t : h.timed) on.push_back(t.buff);
		if (on.empty()) h.bySource.erase(ON_FIRE);
		else h.bySource[ON_FIRE] = std::move(on);
		if (u != nullptr) Finish(*u, h);
		else held.erase(id);
	}
}

void Forget(int32_t unit) { held.erase(unit); }

}
