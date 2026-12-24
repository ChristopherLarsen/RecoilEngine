/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Damage core (step S21): cmb_damage.lua and cmb_impact_patterns.lua as the Lua has them, on DamageState.h's interface.
// No engine include. Requirements: game-build docs/engine/rules/combat-requirements.md; the chain order and the open
// corrections: docs/engine/rules/damage.md. Float maths in the Lua's order; no FMA contraction.

#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Core/Damage/DamageState.h"
#include "Game/KT1/Core/Damage/AreaHit.h"
#include "Game/KT1/Core/Common/SyncMath.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace KT1::Core::Damage {
namespace {

constexpr float ROUND = 0.5f;          // DESIGN: the Lua's math.floor(x + 0.5)
constexpr float PI = 3.14159265358979323846f;   // DESIGN: math.pi
constexpr int32_t MIN_PULSES = 2;      // REQ CMB-006 R6: damage over time needs at least two pulses (the first is the hit)

// a pulse's step: step + floor(seconds * steps a second + 0.5), as the Lua's frame + math.floor(t * FPS + 0.5)
int32_t After(int32_t step, float seconds, int32_t stepsPerSecond) {
	return step + static_cast<int32_t>(std::floor(seconds * static_cast<float>(stepsPerSecond) + ROUND));
}

// the record of a projectile id in a list kept in ascending id; nullptr when absent
template <typename T>
T* Find(std::vector<T>& list, int32_t projectile) {
	auto it = std::lower_bound(list.begin(), list.end(), projectile, [](const T& r, int32_t p) { return r.projectile < p; });
	return (it != list.end() && it->projectile == projectile) ? &*it : nullptr;
}

template <typename T>
T& Insert(std::vector<T>& list, int32_t projectile) {
	auto it = std::lower_bound(list.begin(), list.end(), projectile, [](const T& r, int32_t p) { return r.projectile < p; });
	if (it != list.end() && it->projectile == projectile) return *it;
	it = list.insert(it, T{});
	it->projectile = projectile;
	return *it;
}

template <typename T>
void Erase(std::vector<T>& list, int32_t projectile) {
	auto it = std::lower_bound(list.begin(), list.end(), projectile, [](const T& r, int32_t p) { return r.projectile < p; });
	if (it != list.end() && it->projectile == projectile) list.erase(it);
}

DenseIndex::Slot SlotFor(DamageState& state, int32_t unit) {
	if (!state.hurt.InRange(unit)) return NONE;
	if (!state.hurt.Has(unit)) return state.hurt.Add(unit);
	return state.hurt.SlotOf(unit);
}

HitResult Zero(const Hit& hit, uint8_t rule) { return {0, 0, hit.paralyzer, rule}; }

} // namespace

DamageParams MakeParams(const DamageConfig& c, int32_t stepsPerSecond) {
	DamageParams p;
	p.deathThreshold = c.death_threshold;
	p.wallSpill = c.wall_spill_fraction;
	p.elmosPerMu = c.elmos_per_mu;
	p.stepsPerSecond = std::max<int32_t>(1, stepsPerSecond);
	p.twoStageFirst = c.two_stage_first_fraction;
	p.twoStageSecond = c.two_stage_second_fraction;
	p.twoStageDelayS = c.two_stage_second_delay_s;
	p.weaveHoldS = c.weave_hold_s;
	p.weaveStartMu = c.weave_start_amplitude_mu;
	p.weaveStepS = c.weave_step_s;
	p.weaveEndMu = c.weave_end_amplitude_mu;
	p.weaveEndFrequency = c.weave_end_frequency;
	p.weaveFrequencyPerAmplitude = c.weave_frequency_per_amplitude;
	p.weaveMinFrequency = c.weave_min_frequency;
	p.weaveStepsMu.clear();
	for (const WeaveStep& s : c.weave_steps) p.weaveStepsMu.push_back(s.amplitude_mu);
	return p;
}

// ---- armour (REQ CMB-007 v2) ----

void ArmourTable::Build(const DamageConfig& c) {
	classes.clear(); types.clear(); mults.clear();
	for (const ArmourClass& a : c.armour) {
		classes.push_back(a.name);
		for (const ArmourMult& m : a.mults)
			if (std::find(types.begin(), types.end(), m.type) == types.end()) types.push_back(m.type);
	}
	mults.assign(classes.size() * types.size(), 1.0f);                 // R3: a type not listed counts 1
	for (size_t i = 0; i < c.armour.size(); ++i)
		for (const ArmourMult& m : c.armour[i].mults) {
			const size_t t = std::find(types.begin(), types.end(), m.type) - types.begin();
			mults[i * types.size() + t] = m.mult;
		}
	auto at = [](const std::vector<std::string>& v, const std::string& s) {
		const auto it = std::find(v.begin(), v.end(), s);
		return it == v.end() ? NONE : static_cast<int32_t>(it - v.begin());
	};
	fallbackClass = at(classes, c.default_armour_class);
	fallbackType = at(types, c.default_damage_type);
}

int32_t ArmourTable::ClassIndex(std::string_view name) const {
	for (size_t i = 0; i < classes.size(); ++i) if (classes[i] == name) return static_cast<int32_t>(i);
	return name.empty() ? fallbackClass : NONE;   // REQ CMB-007 v3 R1, PARITY: Unit.cpp:2243-2284, 14427-14446: no row of that name, no multipliers
}

int32_t ArmourTable::TypeIndex(std::string_view type) const {
	if (type.empty()) return fallbackType;
	for (size_t i = 0; i < types.size(); ++i) if (types[i] == type) return static_cast<int32_t>(i);
	return NONE;
}

float ArmourTable::Mult(int32_t classIndex, int32_t typeIndex) const {
	if (classIndex < 0 || typeIndex < 0 || static_cast<size_t>(classIndex) >= classes.size() || static_cast<size_t>(typeIndex) >= types.size())
		return 1.0f;                                                   // R2, R3: unlisted counts 1
	return mults[static_cast<size_t>(classIndex) * types.size() + static_cast<size_t>(typeIndex)];
}

float UnitDefArmourMult(const ArmourTable& table, const DamageDefs& defs, int32_t unitDef, const char* damageType) {
	if (unitDef < 0 || static_cast<size_t>(unitDef) >= defs.units.size()) return 1.0f;
	return table.Mult(defs.units[static_cast<size_t>(unitDef)].armourClass, table.TypeIndex(damageType != nullptr ? damageType : ""));
}

// ---- state ----

void DamageState::Init(int32_t maxUnits) {
	hurt.Init(maxUnits);
	lastHit.Init(hurt);
	lastKill.Init(hurt);
	shots.clear(); dots.clear(); stages.clear(); parents.clear(); children.clear();
	inDot = inSplash = inStage = inSpill = false;
	splits = 0;
}

void DamageState::UnitCreated(int32_t unit) {
	// A source need never have been hurt. Keep outstanding effects, but the
	// next occupant of its id cannot own them or receive their kill credit.
	for (DotPulse& p : dots) if (p.attacker == unit) p.attacker = NONE;
	for (PatternPulse& p : stages) if (p.attacker == unit) p.attacker = NONE;
	for (SplitParent& p : parents) if (p.owner == unit) p.owner = NONE;
	for (ShotMemory& m : shots) std::erase(m.hit, unit);
	// Point effects belonged to the previous unit. Area effects still apply to the location.
	std::erase_if(dots, [unit](const DotPulse& p) { return !p.area && p.unit == unit; });
	if (!hurt.Has(unit)) return;
	const auto move = hurt.Remove(unit);
	lastHit.Apply(move);
	lastKill.Apply(move);
}

// ---- UnitPreDamaged, cmb_damage (layer -10) ----

HitResult DamageRules(DamageState& state, const DamageDefs& defs, const DamageParams& params, const Hit& hit, int32_t step, World& world) {
	const UnitRules* ud = defs.Unit(hit.unitDef);
	if (ud == nullptr || !ud->damageable) return Zero(hit, RULE_UNDAMAGEABLE);   // CMB-008 R1 (an unknown def: the Lua's nil)
	if (hit.attacker != NONE && world.Truce(world.UnitTeam(hit.attacker), hit.unitTeam)) return Zero(hit, RULE_TRUCE);
	if ((ud->kind & KIND_STRATEGIC_BOMBER) != 0 && hit.attacker != NONE && hit.attacker != hit.unit && world.UnitTeam(hit.attacker) == hit.unitTeam) {
		const UnitRules* from = defs.Unit(world.UnitDefOf(hit.attacker));
		if (from != nullptr && (from->kind & KIND_STRATEGIC_BOMBER) != 0) return Zero(hit, RULE_FRIENDLY);
	}
	const WeaponRules* wr = defs.Weapon(hit.weaponDef);
	const WeaponRules* w = (wr != nullptr && wr->rules) ? wr : nullptr;
	if (w != nullptr && w->splashRadiusMu > 0 && !state.inSplash && !state.inDot && !state.inSpill && !state.inStage) return Zero(hit, RULE_SPLASH_DROP);   // the area hit is the Explosion's
	float damage = hit.damage;
	uint8_t rules = RULE_NONE;
	if (w != nullptr) {
		if (hit.attacker == hit.unit && !w->selfDamage) return Zero(hit, RULE_NO_DAMAGE);   // CMB-006 R3
		// PARITY (D20): DamageFriendly is an area rule; a direct hit on an ally (collide-friendly) lands
		if ((w->radius > 0 || state.inSplash || state.inDot) && hit.attacker != NONE && hit.attacker != hit.unit
			&& world.ValidUnit(hit.attacker) && !w->friendlyFire && world.Allied(world.UnitTeam(hit.attacker), hit.unitTeam))
			return Zero(hit, RULE_FRIENDLY);                                                  // CMB-006 R2
		if (w->initial > 0 && hit.projectile >= 0 && !state.inDot && !state.inSplash) {      // CMB-006 v3 R5
			ShotMemory& m = Insert(state.shots, hit.projectile);
			if (w->radius > 0) {                                                                // an area hit: every unit once
				if (std::find(m.hit.begin(), m.hit.end(), hit.unit) == m.hit.end()) {
					m.hit.push_back(hit.unit);
					damage = damage + w->initial;
					rules |= RULE_INITIAL;
				}
			} else if (!m.first) {
				m.first = true;
				damage = damage + w->initial;
				rules |= RULE_INITIAL;
			}
		}
		if (w->dotTime > 0 && w->dotPulses >= MIN_PULSES && !state.inDot && !w->patternDot && hit.projectile >= 0) {
			ShotMemory* seen = Find(state.shots, hit.projectile);
			if (!(w->radius > 0 && seen != nullptr && seen->dot)) {
				ShotMemory& m = Insert(state.shots, hit.projectile);
				m.dot = true;                                                                  // an area shot pulses once (a point shot each hit, as the Lua)
				const float gap = w->dotTime / (w->dotPulses - 1);          // CMB-006 R6
				float pos[3] = {};
				if (w->radius > 0 && m.impact) { pos[0] = m.at[0]; pos[1] = m.at[1]; pos[2] = m.at[2]; }   // v5: the impact point
				else world.Position(hit.unit, pos);
				for (int32_t i = 1; static_cast<float>(i) <= w->dotPulses - 1; ++i) {
					DotPulse p;
					p.atStep = After(step, static_cast<float>(i) * gap, params.stepsPerSecond);
					p.unit = hit.unit; p.weaponDef = hit.weaponDef; p.attacker = hit.attacker; p.area = w->radius > 0;
					p.pos[0] = pos[0]; p.pos[1] = pos[1]; p.pos[2] = pos[2];
					p.amount = w->damage;
					state.dots.push_back(p);
				}
			}
		}
	}
	if (damage <= 0) return Zero(hit, static_cast<uint8_t>(rules | RULE_NO_DAMAGE));          // CMB-006 R4
	if ((ud->kind & KIND_WALL) != 0 && !state.inSpill && !hit.paralyzer && params.wallSpill > 0) {
		std::vector<int32_t> beside;
		world.WallsBeside(hit.unit, beside);
		state.inSpill = true;
		for (const int32_t v : beside) world.AddDamage(v, damage * params.wallSpill, hit.attacker, hit.weaponDef);
		state.inSpill = false;
	}
	return {damage, 0, hit.paralyzer, rules};                                                 // CMB-006 R7: no push
}

// ---- UnitPreDamaged, cmb_impact_patterns (layer -9), on the chain's answer so far ----

HitResult PatternRules(DamageState& state, const DamageDefs& defs, const DamageParams& params, const Hit& hit, const HitResult& in, World& world) {
	HitResult r = in;
	r.impulse = 0;
	const SplitChild* c = hit.projectile >= 0 ? Find(state.children, hit.projectile) : nullptr;
	const WeaponRules* cw = c != nullptr ? defs.Weapon(c->weaponDef) : nullptr;
	const WeaponRules* w = defs.Weapon(hit.weaponDef);
	if (c != nullptr && c->share >= 0) {                                                           // 07-061: a cluster child's share replaces 1 / split_count (0: visual)
		r.damage = in.damage * c->share;
		r.rules |= RULE_PATTERN;
	} else if (cw != nullptr && cw->splitCount > 0) {                                                    // CMB-022 R5: a child carries 1 / split_count
		r.damage = in.damage / static_cast<float>(cw->splitCount);
		r.rules |= RULE_PATTERN;
	} else if (w != nullptr && w->pattern == Pattern::TwoStage && !state.inStage && params.twoStageFirst >= 0) {
		r.damage = in.damage * params.twoStageFirst;                                             // R4: the engine's hit is the first stage
		r.rules |= RULE_PATTERN;
	}
	const DenseIndex::Slot s = SlotFor(state, hit.unit);
	// CMB-008 R2 uses the amount this stage actually removes from health.
	const UnitRules* ud = defs.Unit(hit.unitDef);
	if (!hit.paralyzer && r.damage > 0 && ud != nullptr && (ud->profiled || (w != nullptr && w->rules))) {
		float hp = 0, maxHp = 0;
		if (world.Health(hit.unit, hp, maxHp) && hp - r.damage < params.deathThreshold) {
			if (s != NONE) state.lastKill[s] = KillRecord{true, r.damage, hp, maxHp};
			r.damage = std::max(r.damage, hp);
			r.rules |= RULE_KILL;
		}
	}
	if (s != NONE) state.lastHit[s] = r;
	return r;
}

float FirstHitAmount(const DamageDefs& defs, const DamageParams& params, int32_t weaponDef, float engineDamage) {
	const WeaponRules* w = defs.Weapon(weaponDef);
	if (w == nullptr || !w->rules) return engineDamage;
	float d = engineDamage;
	if (w->initial > 0 && w->radius > 0) d = d + w->initial;                                       // DamageRules: every unit once
	if (w->pattern == Pattern::TwoStage && params.twoStageFirst >= 0) d = d * params.twoStageFirst;   // PatternRules
	return d;
}

// ---- Explosion ----

int32_t SplashExplosion(DamageState& state, const DamageDefs& defs, const DamageParams& params, int32_t weaponDef, const float (&pos)[3],
	int32_t attacker, World& world) {
	const WeaponRules* w = defs.Weapon(weaponDef);
	if (w == nullptr || !w->rules || !(w->splashRadiusMu > 0)) return 0;
	const float full = w->damage + w->initial;
	std::vector<int32_t> units;
	// PARITY (damage-parity 2026-12-18, D5/D24): the area hit reaches every unit whose collision volume meets a 3D sphere
	// of the radius, the edge inside: the explosion's own test, so high air and deep subs escape ground splash
	world.UnitsInBlast(pos, w->splashRadiusMu * params.elmosPerMu, units);
	int32_t hit = 0;
	for (const int32_t v : units) {
		if (v == attacker && !w->selfDamage) continue;
		state.inSplash = true;
		const AreaHit area(v);
		world.AddDamage(v, full, attacker, weaponDef);
		state.inSplash = false;
		hit += 1;
	}
	return hit;
}

bool PatternImpact(DamageState& state, const DamageDefs& defs, const DamageParams& params, int32_t weaponDef, const float (&pos)[3],
	int32_t attacker, int32_t step, Projectiles::HitEnd end) {
	const WeaponRules* w = defs.Weapon(weaponDef);
	if (w == nullptr || (w->pattern != Pattern::Incendiary && w->pattern != Pattern::TwoStage)) return false;
	auto schedule = [&](int32_t at, float amount) {
		PatternPulse p;
		p.atStep = at; p.weaponDef = weaponDef; p.attacker = attacker;
		p.pos[0] = pos[0]; p.pos[1] = pos[1]; p.pos[2] = pos[2];
		p.radius = w->radius; p.amount = amount;
		p.end = end;
		state.stages.push_back(p);
	};
	if (w->pattern == Pattern::Incendiary && w->dotPulses >= MIN_PULSES && w->dotTime > 0) {            // R3
		const float gap = w->dotTime / (w->dotPulses - 1);                    // CMB-006 R6 spacing
		for (int32_t i = 1; static_cast<float>(i) <= w->dotPulses - 1; ++i)
			schedule(After(step, static_cast<float>(i) * gap, params.stepsPerSecond), w->patternDamage);
	} else if (w->pattern == Pattern::TwoStage && params.twoStageSecond >= 0 && params.twoStageDelayS >= 0) {   // R4
		schedule(After(step, params.twoStageDelayS, params.stepsPerSecond), w->patternDamage * params.twoStageSecond);
	}
	return true;
}

void ClusterExplosion(DamageState& state, const DamageDefs& defs, const DamageParams& params, int32_t weaponDef, const float (&pos)[3],
	int32_t attacker, int32_t projectile, World& world, Projectiles::HitEnd end) {
	const WeaponRules* w = defs.Weapon(weaponDef);
	if (w == nullptr || w->pattern != Pattern::ClusterVisual || projectile < 0) return;
	if (Find(state.parents, projectile) == nullptr) return;                    // only the tracked parent, once
	Erase(state.parents, projectile);                                          // the guard: a second impact spawns nothing
	// PARITY: lua/sim cybranprojectiles.lua:494-508 (CNeutronClusterBombProjectile): every impact type throws but 'Air', an end of life above
	// the water with nothing struck; a hit on a flying unit is 'UnitAir' and throws. The first impact counts either way.
	if (end.struck == Projectiles::Struck::Nothing && end.cause == Projectiles::EndCause::InPlace && pos[1] >= 0) return;
	if (w->clusterChildWeapon == NONE || w->clusterCount <= 0) return;
	const int32_t team = (attacker != NONE && world.ValidUnit(attacker)) ? world.UnitTeam(attacker) : NONE;
	struct Span { float lo, hi; };
	struct ChildVel { Span x, y, z; };
	// the neutron cluster's absolute child velocities, MU/s, each axis' range (07-016 §1C)
	constexpr std::array<ChildVel, 7> RANGES = {{
		{{0.0f, 0.0f}, {1.0f, 3.0f}, {1.5f, 3.0f}},
		{{1.0f, 2.0f}, {1.0f, 3.0f}, {1.0f, 2.0f}},
		{{0.0f, 0.0f}, {1.0f, 3.0f}, {-3.0f, -1.5f}},
		{{1.5f, 3.0f}, {1.0f, 3.0f}, {0.0f, 0.0f}},
		{{-2.0f, -1.0f}, {1.0f, 3.0f}, {-2.0f, -1.0f}},
		{{-2.5f, -1.5f}, {1.0f, 3.0f}, {0.0f, 0.0f}},
		{{-2.0f, -1.0f}, {1.0f, 3.0f}, {2.0f, 4.0f}},
	}};
	constexpr float BOOST = 1.01f;                                             // DESIGN: our values, the originals +~1%
	const float scale = params.elmosPerMu / static_cast<float>(std::max<int32_t>(1, params.stepsPerSecond));
	// The bomb lies on the surface it struck, where a child would strike it too in its first step (L22122): they start just above.
	constexpr float CLEAR = 1.0f;                                              // DESIGN: elmos
	const float from[3] = {pos[0], std::max(pos[1], world.GroundHeight(pos[0], pos[2])) + CLEAR, pos[2]};
	for (int32_t k = 0; k < w->clusterCount; ++k) {
		const ChildVel& r = RANGES[static_cast<size_t>(k) % RANGES.size()];
		const float rx = world.Random(), ry = world.Random(), rz = world.Random();
		const float vel[3] = {
			(r.x.lo + rx * (r.x.hi - r.x.lo)) * BOOST * scale,
			(r.y.lo + ry * (r.y.hi - r.y.lo)) * BOOST * scale,
			(r.z.lo + rz * (r.z.hi - r.z.lo)) * BOOST * scale,
		};
		world.SpawnChild(w->clusterChildWeapon, from, vel, attacker, team);   // no SetAim, no Delete: the engine's impact runs on
	}
}

// ---- projectiles ----

void ExplosionAt(DamageState& state, const DamageDefs& defs, int32_t weaponDef, int32_t projectile, const float (&pos)[3]) {
	const WeaponRules* w = defs.Weapon(weaponDef);
	if (projectile < 0 || w == nullptr || !(w->radius > 0) || !(w->dotTime > 0) || w->dotPulses < MIN_PULSES || w->patternDot) return;
	ShotMemory& m = Insert(state.shots, projectile);
	m.impact = true;
	m.at[0] = pos[0]; m.at[1] = pos[1]; m.at[2] = pos[2];
}

void ProjectileCreated(DamageState& state, const DamageDefs& defs, int32_t projectile, int32_t owner, int32_t weaponDef) {
	Erase(state.shots, projectile);                                                  // the id's earlier projectile is long gone
	const WeaponRules* w = defs.Weapon(weaponDef);
	if (w == nullptr || Find(state.children, projectile) != nullptr) return;
	const bool cluster = w->clusterTrigger != ClusterTrigger::None && w->clusterChildWeapon >= 0 && w->clusterCount > 0;   // 07-061, 07-019
	const bool track = w->split || cluster || (w->pattern == Pattern::Fragment && w->fragCount > 0)
		|| (w->pattern == Pattern::ClusterVisual && w->clusterCount > 0);
	if (!track) return;
	SplitParent& p = Insert(state.parents, projectile);
	p.weaponDef = weaponDef;
	p.owner = owner;
	p.stage = 0;
}

void AdoptChild(DamageState& state, int32_t projectile, int32_t weaponDef, int32_t step) {
	Erase(state.parents, projectile);
	SplitChild& c = Insert(state.children, projectile);
	c.weaponDef = weaponDef;
	c.bornStep = step;
}

void ProjectileDestroyed(DamageState& state, int32_t projectile) {
	// the shot's memory stays: a hit under this id after the projectile is gone must not get the initial damage or schedule an
	// area shot's pulses again (CMB-006 R5, R6); a new projectile under this id clears it (ProjectileCreated). An explosion's
	// own hits all land in the impact call (DS-000161)
	Erase(state.parents, projectile);
	Erase(state.children, projectile);
}

// 07-019 / 07-061: one parent's children, the general path for every cluster trigger. Inherit: the parent's
// velocity; Scatter: vy then vh from Random, azimuth 2 pi k / count; Rows: child k draws x, y, z from its own
// row (Random in x, y, z order), times clusterVelScale. Each child gets the parent's aim and owner, never splits again.
static void SpawnClusterChildren(DamageState& state, const WeaponRules& w, const SplitParent& parent, int32_t projectile,
	const float (&pos)[3], int32_t step, World& world) {
	float parentVel[3] = {};
	if (w.clusterVelMode == ClusterVelMode::Inherit) world.ProjectileVelocity(projectile, parentVel);
	const ProjectileAim aim = w.clusterTrigger == ClusterTrigger::Killed ? world.GroundAim(projectile) : world.Aim(projectile);
	const int32_t team = (parent.owner != NONE && world.ValidUnit(parent.owner)) ? world.UnitTeam(parent.owner) : NONE;
	const size_t rows = w.clusterVelRows.size() / 6;
	constexpr float TAU = 6.2831855f;
	for (int32_t k = 0; k < w.clusterCount; ++k) {
		float vel[3] = {};
		if (w.clusterVelMode == ClusterVelMode::Inherit) {
			vel[0] = parentVel[0]; vel[1] = parentVel[1]; vel[2] = parentVel[2];
		} else if (w.clusterVelMode == ClusterVelMode::Rows && rows > 0) {
			const float* r = &w.clusterVelRows[(static_cast<size_t>(k) % rows) * 6];
			for (int a = 0; a < 3; ++a)
				vel[a] = (r[2 * a] + (r[2 * a + 1] - r[2 * a]) * world.Random()) * w.clusterVelScale;
		} else {   // Scatter: vy then the horizontal magnitude, from Random, per child in k order
			const float vy = w.clusterVyMin + (w.clusterVyMax - w.clusterVyMin) * world.Random();
			const float vh = w.clusterVhMin + (w.clusterVhMax - w.clusterVhMin) * world.Random();
			const float azimuth = TAU * static_cast<float>(k) / static_cast<float>(w.clusterCount);
			vel[0] = vh * SyncMath::Cos(azimuth);
			vel[1] = vy;
			vel[2] = vh * SyncMath::Sin(azimuth);
		}
		const int32_t cid = world.SpawnChild(w.clusterChildWeapon, pos, vel, parent.owner, team);
		if (cid == NONE) continue;
		Erase(state.parents, cid);   // ProjectileCreated ran inside the spawn: a child never clusters
		SplitChild& c = Insert(state.children, cid);
		c.weaponDef = w.clusterChildWeapon;
		c.bornStep = step;
		c.share = w.clusterDamageShare;
		if (aim.present) world.SetAim(cid, aim);
	}
}

// 07-061, generalizing RunSplits: the parent's impact bursts it into clusterCount children of
// clusterChildWeapon. The parent record is the once-only latch, taken even on an air hit (then: no children).
void ClusterImpact(DamageState& state, const DamageDefs& defs, int32_t projectile, const float (&pos)[3], bool airHit, int32_t step, World& world) {
	SplitParent* pp = Find(state.parents, projectile);
	if (pp == nullptr) return;
	const SplitParent parent = *pp;
	Erase(state.parents, projectile);
	if (airHit) return;
	const WeaponRules* w = defs.Weapon(parent.weaponDef);
	if (w == nullptr || w->clusterTrigger != ClusterTrigger::Impact || w->clusterChildWeapon < 0 || w->clusterCount <= 0) return;
	SpawnClusterChildren(state, *w, parent, projectile, pos, step, world);
}

// PARITY:projectiles (split damage): killed by damage, a missile leaves its children behind; an impact never does
bool ClusterKilled(DamageState& state, const DamageDefs& defs, int32_t projectile, const float (&pos)[3], int32_t step, World& world) {
	SplitParent* pp = Find(state.parents, projectile);
	if (pp == nullptr) return false;
	const SplitParent parent = *pp;
	const WeaponRules* w = defs.Weapon(parent.weaponDef);
	if (w == nullptr || w->clusterTrigger != ClusterTrigger::Killed || w->clusterChildWeapon < 0 || w->clusterCount <= 0) return false;
	Erase(state.parents, projectile);
	SpawnClusterChildren(state, *w, parent, projectile, pos, step, world);
	state.splits += 1;
	return true;
}

// ---- after the move: cmb_damage's GameFrame, then cmb_impact_patterns' (splits, then pulses) ----

void RunDotPulses(DamageState& state, const DamageDefs& defs, int32_t step, World& world) {
	if (state.dots.empty()) return;
	std::vector<DotPulse> keep;
	std::vector<int32_t> units;
	const std::vector<DotPulse> due = state.dots;                     // AddDamage re-enters the chain; inDot keeps it from adding pulses
	for (const DotPulse& p : due) {
		if (step < p.atStep) { keep.push_back(p); continue; }
		const WeaponRules* w = defs.Weapon(p.weaponDef);
		state.inDot = true;
		if (p.area) {
			units.clear();
			if (w != nullptr) {
				world.FollowUpShield(p.weaponDef, p.pos, w->radius, p.amount, p.attacker);   // CMB-006 v5 R6
				world.UnitsInBlast(p.pos, w->radius, units);                               // v5 R2: as the first hit, the edge inside
			}
			for (const int32_t v : units)
				if (v != p.attacker || (w != nullptr && w->selfDamage)) {                // CMB-006 R3: never the firing unit
					const AreaHit area(v);
					world.AddDamage(v, p.amount, p.attacker, p.weaponDef);
				}
		} else if (world.ValidUnit(p.unit) && !world.DeadUnit(p.unit) && (p.unit != p.attacker || (w && w->selfDamage))) {            // a single target: stops if gone
			world.AddDamage(p.unit, p.amount, p.attacker, p.weaponDef);
		}
		state.inDot = false;
		DotTick t;
		t.unit = p.area ? NONE : p.unit;
		t.pos[0] = p.pos[0]; t.pos[1] = p.pos[1]; t.pos[2] = p.pos[2];
		t.radius = (p.area && w != nullptr) ? w->radius : 0;
		world.Show(t);                                                               // look only
	}
	state.dots = std::move(keep);
}

// PARITY:projectiles (the splitting shell): what its pieces fly with. They are slower than the shell and still come down where
// it would have, so they fall slower: over the time the shell has left, stretched by as much as they are slower.
namespace {
constexpr float SHELL_FALL_MU = 4.9f;        // PARITY:projectiles MU/s2, the fall the shell's time left is worked out with
constexpr float PIECE_LIFT_MU = 2.0f;        // PARITY:projectiles MU/s, upward, at the second split
constexpr float PIECE_SPREAD_VARY = 0.1f;    // PARITY:projectiles share, each way

struct Pieces {
	float muPerS = 0;    // one MU/s in elmos a step
	float slow = 0;      // the shell's velocity times this
	float steps = 0;     // until they come down; 0: the shell does not fly
	float fall = 0;      // elmos a step, each step
	float spread = 0;    // elmos a step, sideways
};

Pieces PiecesOf(const float (&vel)[3], float height, float radius, float speedMu, const DamageParams& params) {
	Pieces f;
	const float sps = static_cast<float>(std::max<int32_t>(1, params.stepsPerSecond));
	f.muPerS = params.elmosPerMu / sps;
	const float speed = std::sqrt(vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2]);
	const float g = SHELL_FALL_MU * f.muPerS / sps;
	if (!(speed > 0) || !(speedMu > 0) || !(g > 0) || !(height > 0)) return f;
	f.slow = speedMu * f.muPerS / speed;
	const float down = -vel[1];
	f.steps = (std::sqrt(down * down + 2.0f * g * height) - down) / g / f.slow;
	f.fall = g * f.slow * f.slow;
	f.spread = radius / f.steps;
	return f;
}

// PARITY:projectiles TIFFragmentationSensorShell01_script.lua:18-68, SIFThunthoArtilleryShell01_script.lua:28-66: a light shell's
// pieces go its way plus a push to the side, all at one speed, and fall as shells do. Each does the shell's full damage
void SplitAcross(DamageState& state, const WeaponRules& w, const DamageParams& params, const SplitParent& p, int32_t shell,
	const float (&pos)[3], const float (&vel)[3], bool struck, World& world) {
	const float sps = static_cast<float>(std::max<int32_t>(1, params.stepsPerSecond));
	const float muPerS = params.elmosPerMu / sps;
	int32_t team = world.ProjectileTeam(shell);
	if (team == NONE && p.owner != NONE && world.ValidUnit(p.owner)) team = world.UnitTeam(p.owner);
	if (w.fragSightMu > 0) world.LeaveSight(team, pos[0], pos[2], w.fragSightMu, w.fragSightS);
	world.SplitEffect(p.weaponDef, pos);
	const int32_t sides = w.fragCentre ? w.fragCount - 1 : w.fragCount;
	const float gap = w.fragAngleStep > 0 ? w.fragAngleStep : 2.0f * PI / static_cast<float>(std::max<int32_t>(1, sides));
	const float vary = gap * w.fragAngleVary;
	const float start = gap * world.Random();
	for (int32_t k = struck ? 1 : 0; k < w.fragCount; ++k) {                     // struck: the hit was the first piece
		float cvel[3] = {vel[0], vel[1], vel[2]};
		if (!w.fragCentre || k > 0) {
			const float a = start + gap * static_cast<float>(w.fragCentre ? k - 1 : k);
			const float ax = a + vary * (2.0f * world.Random() - 1.0f), az = a + vary * (2.0f * world.Random() - 1.0f);
			cvel[0] += SyncMath::Sin(ax) * w.fragSideMu * muPerS;
			cvel[2] += SyncMath::Cos(az) * w.fragSideMu * muPerS;
		}
		const float len = std::sqrt(cvel[0] * cvel[0] + cvel[1] * cvel[1] + cvel[2] * cvel[2]);
		const float scale = len > 0 ? w.fragChildSpeed * muPerS / len : 0.0f;
		for (float& c : cvel) c *= scale;
		const int32_t cid = world.SpawnChild(p.weaponDef, pos, cvel, p.owner, team);
		if (cid == NONE) continue;
		world.SplitPiece(cid);
		world.FlyFree(cid, cvel, SHELL_FALL_MU * muPerS / sps);
		Erase(state.parents, cid);                                                // ProjectileCreated ran inside the spawn: a piece never splits
	}
	state.splits += 1;
}
} // namespace

void FragmentImpact(DamageState& state, const DamageDefs& defs, const DamageParams& params, int32_t projectile, const float (&pos)[3], World& world) {
	const SplitParent* pp = Find(state.parents, projectile);
	if (pp == nullptr) return;
	const SplitParent p = *pp;
	const WeaponRules* w = defs.Weapon(p.weaponDef);
	if (w == nullptr || w->pattern != Pattern::Fragment || !(w->fragSideMu > 0)) return;
	Erase(state.parents, projectile);
	float vel[3] = {};
	world.ProjectileVelocity(projectile, vel);
	const float back[3] = {pos[0] - vel[0], pos[1] - vel[1], pos[2] - vel[2]};   // a step back, outside what it struck: the pieces strike it too
	SplitAcross(state, *w, params, p, projectile, back, vel, true, world);
}

void RunSplits(DamageState& state, const DamageDefs& defs, const DamageParams& params, int32_t step, World& world) {
	if (state.parents.empty() && state.children.empty()) return;
	std::vector<int32_t> ids;
	for (const SplitParent& p : state.parents) ids.push_back(p.projectile);         // ascending, before any spawn
	for (const int32_t pro : ids) {                                                  // 07-019: mid-flight cluster triggers
		SplitParent* pp = Find(state.parents, pro);
		if (pp == nullptr) continue;
		if (pp->seenStep < 0) pp->seenStep = step;
		const SplitParent p = *pp;
		const WeaponRules* w = defs.Weapon(p.weaponDef);
		if (w == nullptr || w->clusterChildWeapon < 0 || w->clusterCount <= 0) continue;
		if (w->clusterTrigger != ClusterTrigger::Water && w->clusterTrigger != ClusterTrigger::Time) continue;
		float pos[3] = {};
		if (!world.ProjectilePosition(pro, pos)) { Erase(state.parents, pro); continue; }
		const bool due = w->clusterTrigger == ClusterTrigger::Water ? pos[1] < 0
			: (w->clusterTimeS >= 0 && step >= After(p.seenStep, w->clusterTimeS, params.stepsPerSecond));
		if (!due) continue;
		Erase(state.parents, pro);                                                   // once: the parent becomes its children
		SpawnClusterChildren(state, *w, p, pro, pos, step, world);
		world.DeleteProjectile(pro);
		state.splits += 1;
	}
	ids.clear();
	for (const SplitParent& p : state.parents) ids.push_back(p.projectile);
	for (const int32_t pro : ids) {
		SplitParent* pp = Find(state.parents, pro);
		if (pp == nullptr) continue;
		const SplitParent p = *pp;
		const WeaponRules* w = defs.Weapon(p.weaponDef);
		if (w == nullptr || !w->split) continue;                                     // fragment and cluster parents are not torpedoes
		float pos[3] = {};
		if (!world.ProjectilePosition(pro, pos)) { Erase(state.parents, pro); continue; }
		if (!(pos[1] < 0)) continue;
		Erase(state.parents, pro);                                                   // R5: under the surface: it splits
		float vel[3] = {};
		world.ProjectileVelocity(pro, vel);
		const ProjectileAim aim = world.Aim(pro);
		const int32_t team = (p.owner != NONE && world.ValidUnit(p.owner)) ? world.UnitTeam(p.owner) : NONE;
		for (int32_t k = 0; w != nullptr && k < w->splitCount; ++k) {
			const int32_t cid = world.SpawnChild(p.weaponDef, pos, vel, p.owner, team);
			if (cid == NONE) continue;
			Erase(state.parents, cid);                                                // ProjectileCreated ran inside the spawn: a child never splits
			SplitChild& c = Insert(state.children, cid);
			c.weaponDef = p.weaponDef;
			c.bornStep = step;
			if (aim.present) world.SetAim(cid, aim);
		}
		world.DeleteProjectile(pro);
		state.splits += 1;
	}
	ids.clear();
	for (const SplitParent& p : state.parents) ids.push_back(p.projectile);         // fragment shells, before any spawn
	for (const int32_t pro : ids) {
		SplitParent* pp = Find(state.parents, pro);
		if (pp == nullptr) continue;
		const SplitParent p = *pp;
		const WeaponRules* w = defs.Weapon(p.weaponDef);
		if (w == nullptr || w->pattern != Pattern::Fragment) continue;
		const bool stage1 = p.stage >= 1;
		const int32_t count = stage1 ? w->frag2Count : w->fragCount;
		const float heightMu = stage1 ? w->frag2HeightMu : w->fragHeightMu;
		const float radiusMu = stage1 ? w->frag2RadiusMu : w->fragRadiusMu;
		const float childSpeed = stage1 ? w->frag2ChildSpeed : w->fragChildSpeed;   // MU/s
		if (count <= 0) continue;
		float pos[3] = {};
		if (!world.ProjectilePosition(pro, pos)) { Erase(state.parents, pro); continue; }
		float vel[3] = {};
		world.ProjectileVelocity(pro, vel);
		if (!(vel[1] < 0)) continue;                                                 // only while descending
		const float ground = std::max(world.GroundHeight(pos[0], pos[2]), 0.0f);     // water at 0: the effective surface
		if (!(pos[1] - ground < heightMu * params.elmosPerMu)) continue;
		Erase(state.parents, pro);
		if (w->fragSideMu > 0) {
			SplitAcross(state, *w, params, p, pro, pos, vel, false, world);
			world.DeleteProjectile(pro);
			continue;
		}
		const int32_t team = (p.owner != NONE && world.ValidUnit(p.owner)) ? world.UnitTeam(p.owner) : NONE;
		const Pieces f = PiecesOf(vel, heightMu * params.elmosPerMu, radiusMu * params.elmosPerMu, childSpeed, params);
		if (!(f.steps > 0)) { world.DeleteProjectile(pro); state.splits += 1; continue; }
		const float lift = stage1 ? PIECE_LIFT_MU * f.muPerS : 0.0f;
		for (int32_t k = 0; k < count; ++k) {
			float cvel[3] = {vel[0] * f.slow, vel[1] * f.slow + lift, vel[2] * f.slow};   // piece 0 stays on the shell's way
			float speed = childSpeed;
			if (k > 0) {                                                             // the others go to all sides of it
				const float a = 2.0f * PI * world.Random();
				const float side = f.spread * (1.0f + PIECE_SPREAD_VARY * (2.0f * world.Random() - 1.0f));
				cvel[0] += SyncMath::Cos(a) * side;
				cvel[2] += SyncMath::Sin(a) * side;
				speed += w->fragSpeedRangeMu * (2.0f * world.Random() - 1.0f);
			}
			const float len = std::sqrt(cvel[0] * cvel[0] + cvel[1] * cvel[1] + cvel[2] * cvel[2]);
			const float scale = len > 0 ? speed * f.muPerS / len : 0.0f;
			for (float& c : cvel) c *= scale;
			const int32_t cid = world.SpawnChild(p.weaponDef, pos, cvel, p.owner, team);
			if (cid == NONE) continue;
			world.FlyFree(cid, cvel, f.fall);                                        // the spawn launched it as a shell of its weapon (L21354)
			Erase(state.parents, cid);                                                // ProjectileCreated ran inside the spawn: stage 0 again
			if (!stage1 && w->frag2Count > 0) {                                       // terminals stay untracked
				SplitParent& np = Insert(state.parents, cid);
				np.weaponDef = p.weaponDef;
				np.owner = p.owner;
				np.stage = 1;
			}
		}
		world.DeleteProjectile(pro);                                                 // the parent deals no damage itself
		state.splits += 1;
	}
	ids.clear();
	for (const SplitChild& c : state.children) ids.push_back(c.projectile);
	const float sps = static_cast<float>(params.stepsPerSecond);
	for (const int32_t cid : ids) {
		const SplitChild* cp = Find(state.children, cid);
		if (cp == nullptr) continue;
		const SplitChild c = *cp;
		const WeaponRules* w = defs.Weapon(c.weaponDef);
		if (w == nullptr) continue;
		const float age = static_cast<float>(step - c.bornStep) / sps;
		float amp = 0, freq = 0;
		SplitWeave(params, *w, age, amp, freq);
		const int32_t every = std::max<int32_t>(1, static_cast<int32_t>(std::floor(sps / std::max(freq, params.weaveMinFrequency) + ROUND)));
		world.SetWeave(cid, amp * params.elmosPerMu, every);
		if (w->selfDestructS >= 0 && age >= w->selfDestructS) {
			Erase(state.children, cid);
			world.BurstProjectile(cid);                                               // it bursts
		}
	}
}

void RunPatternPulses(DamageState& state, const DamageDefs& defs, int32_t step, World& world) {
	if (state.stages.empty()) return;
	std::vector<PatternPulse> keep;
	std::vector<int32_t> units;
	for (size_t i = 0; i < state.stages.size(); ++i) {                               // ipairs(pending): it sees pulses an impact adds meanwhile
		const PatternPulse p = state.stages[i];                                        // a copy: the impact may grow the list
		if (step < p.atStep) { keep.push_back(p); continue; }
		state.inStage = true;
		units.clear();
		world.FollowUpShield(p.weaponDef, p.pos, p.radius, p.amount, p.attacker);    // CMB-022 v4 R3, R4
		world.UnitsInBlast(p.pos, p.radius, units);   // DS-000036: a 3D area like the first hit (FAF DamageArea is a sphere)
		const WeaponRules* w = defs.Weapon(p.weaponDef);
		for (const int32_t v : units)
			if (v != p.attacker || (w != nullptr && w->selfDamage)) {
				const AreaHit area(v);
				world.AddDamage(v, p.amount, p.attacker, p.weaponDef);
			}
		state.inStage = false;
		if (w != nullptr && (w->pattern == Pattern::Incendiary || w->pattern == Pattern::TwoStage)) {   // R4: the second stage's area look too
			DotTick t;
			t.unit = NONE;
			t.pos[0] = p.pos[0]; t.pos[1] = p.pos[1]; t.pos[2] = p.pos[2];
			t.radius = p.radius;
			world.Show(t);
		}
		if (w != nullptr && w->pattern == Pattern::TwoStage && w->hasHitEffect) world.HitEffect(p.weaponDef, p.pos, p.end);   // the second stage shows
	}
	state.stages = std::move(keep);
}

// cmb_drop.lua D.SplitWeave
void SplitWeave(const DamageParams& params, const WeaponRules& weapon, float age, float& amplitudeMu, float& frequency) {
	if (!weapon.splitDecaying) { amplitudeMu = weapon.childWeaveMu; frequency = weapon.childWeaveFrequency; return; }
	if (age < params.weaveHoldS) {
		amplitudeMu = params.weaveStartMu;
		frequency = params.weaveFrequencyPerAmplitude * params.weaveStartMu;
		return;
	}
	if (params.weaveStepS > 0) {
		const int32_t i = static_cast<int32_t>(std::floor((age - params.weaveHoldS) / params.weaveStepS));   // the Lua's index, from 0
		if (i >= 0 && static_cast<size_t>(i) < params.weaveStepsMu.size()) {
			amplitudeMu = params.weaveStepsMu[i];
			frequency = params.weaveFrequencyPerAmplitude * amplitudeMu;
			return;
		}
	}
	amplitudeMu = params.weaveEndMu;
	frequency = params.weaveEndFrequency;
}

} // namespace KT1::Core::Damage
