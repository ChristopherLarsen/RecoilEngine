/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS core: the synced effect logic, part 1: start, the budgeted spawn, explosions, projectiles and the relays
// (fx_core, fx_script_relay, fx_events and the synced halves of fx_blasts, gfx_scorch and fx_depth). Units, features and
// the step's end: FxLogicUnits.cpp. Order and float arithmetic are the Lua's. No engine include.
//
// Gadget order of one explosion (the Lua handler calls by layer): fx_core (-5), fx_blasts (10), fx_wreck_physics (11),
// gfx_scorch (100), fx_script_relay (120). The wreck push is the caller's (ExplodeNearWrecks needs the engine's feature
// sphere query, which WorldQuery does not have); it raises none of the events made here.

#include "Game/KT1/Core/FxEvents/FxLogic.h"

#include <algorithm>
#include <cmath>
#include <string_view>

#include "Game/KT1/Core/Common/DetMath.h"
#include "Game/KT1/Core/Common/Rate.h"

namespace KT1::Core::Fx {

namespace {
constexpr Vec3 UP = {0.0f, 1.0f, 0.0f};   // DESIGN: the Lua's spawn direction
}

// the event map: a row turns the pair (sim event, display event) on. Core knows no def names, so a row with a unit
// class or weapon filter turns nothing on. Also used by FxLogicUnits.cpp.
bool Mapped(const FxEventsConfig& config, std::string_view on, std::string_view display) {
	return std::any_of(config.events.begin(), config.events.end(), [&](const FxEventRow& row) {
		return row.on == on && row.display_event == display && row.unit_class.empty() && row.weapon.empty();
	});
}

// the flat direction from a unit towards the one that shot it; none: 0, 0. Also used by FxLogicUnits.cpp.
void TowardsAttacker(const FxEnv& env, int32_t attacker, const Vec3& from, float& dx, float& dz) {
	dx = dz = 0;
	UnitNow by;
	if (attacker < 0 || !env.world.unit(env.world.ctx, attacker, by)) return;
	const float ax = by.pos.x - from.x;
	const float az = by.pos.z - from.z;
	const float l = std::sqrt(ax * ax + az * az);
	if (l > 1) {
		dx = ax / l;
		dz = az / l;
	}
}

namespace {

constexpr float UNDER_WATER_Y = -5;                  // DESIGN: the explosion generator's; at or below it a strike is under water
constexpr float THROW_LIFT = 0.6f;                   // DESIGN: a throw's part off the surface; a flat shot's then leaves at 31 degrees
constexpr float PRUNE_BEAMS_S = 10;                  // DESIGN: fx_blasts.lua forgets old beam cells this often
constexpr int64_t CONTACT_KEY_UNIT = 4096;           // saved key stride for the stock roster
constexpr int32_t BEAM_KEY_WEAPON = 1000003;         // DESIGN: fx_blasts.lua beam key factor of the weapon
constexpr int32_t BEAM_KEY_X = 1009;                 // DESIGN: fx_blasts.lua beam key factor of the cell's x
constexpr int32_t GATE_F = 73856093;                 // DESIGN: fx_core.lua Gate hash factor of the step
constexpr int32_t GATE_X = 19349663;                 // DESIGN: fx_core.lua Gate hash factor of x
constexpr int32_t GATE_Z = 83492791;                 // DESIGN: fx_core.lua Gate hash factor of z
constexpr int32_t GATE_MOD = 1000003;                // DESIGN: fx_core.lua Gate hash range
constexpr float LEAVE_X = 7;                         // DESIGN: fx_core.lua mark extras hash, factor of x
constexpr float LEAVE_Z = 13;                        // DESIGN: fx_core.lua mark extras hash, factor of z
constexpr float LEAVE_MOD = 101;                     // DESIGN: fx_core.lua mark extras hash range

float F(int32_t v) { return static_cast<float>(v); }

// the per step limits start again with the first request of a step
void FreshLimits(const FxEnv& env) {
	FxState& s = env.state;
	if (s.limitStep == env.step) return;
	s.limitStep = env.step;
	s.abilityUsed = 0;
	s.scriptUsed = 0;
	s.scorchUsed = 0;
	s.blastUsed = 0;
}

bool Take(const FxEnv& env, int32_t& used, int32_t limit) {
	FreshLimits(env);
	if (used >= limit) return false;
	++used;
	return true;
}

// the entry of `key`, in key order; found: it was there
std::vector<KeyStep>::iterator Find(std::vector<KeyStep>& list, int64_t key, bool& found) {
	const auto at = std::lower_bound(list.begin(), list.end(), key, [](const KeyStep& k, int64_t v) { return k.key < v; });
	found = at != list.end() && at->key == key;
	return at;
}

// false: the key was admitted under `gap` steps ago; else it is stamped with this step
bool Spaced(std::vector<KeyStep>& list, int64_t key, int32_t step, int32_t gap) {
	bool found = false;
	const auto at = Find(list, key, found);
	if (!found) {
		list.insert(at, {key, step});
		return true;
	}
	if (step - at->step < gap) return false;
	at->step = step;
	return true;
}

// Keep the saved key format. Float keys lose adjacent effect ids on large unit ids.
int64_t OwnerBase(const FxEnv& env, int64_t unit) {
	return unit * std::max<int64_t>(CONTACT_KEY_UNIT, env.defs.weapons.size());
}

// the shot itself met a unit above the water; units that only its blast reaches do not count
bool StruckUnit(const ExplosionIn& in) {
	using Projectiles::Struck;
	return (in.end.struck == Struck::GroundUnit || in.end.struck == Struck::AirUnit) && in.pos.y > UNDER_WATER_Y;
}

float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// length 1; false: it has none
bool Normalise(Vec3& v) {
	const float l = std::sqrt(Dot(v, v));
	if (!(l > 1e-6f)) return false;   // DESIGN
	v = {v.x / l, v.y / l, v.z / l};
	return true;
}

// the ground's normal for a hit on land; level for water and for a burst in the air
Vec3 SurfaceNormal(const FxEnv& env, const Vec3& pos) {
	const float ground = env.world.groundHeight(env.world.ctx, pos.x, pos.z);
	if (!(ground > 0) || pos.y - ground > env.config.core.gate_land_slack) return UP;
	Vec3 n = UP;
	env.world.groundNormal(env.world.ctx, pos.x, pos.z, n);
	return Normalise(n) ? n : UP;
}

Vec3 HitDir(const FxEnv& env, const SynWeapon& w, const ExplosionIn& in) { return w.throws ? ThrowDir(env, in) : UP; }

// fx_core: the weapon's hit set, or its own unit set where the shot struck a unit.
// PARITY:lua Projectile.OnImpact: one set per strike, by what was struck and whatever the damage; under water always the underwater
// one, which is the hit set's
void HitSet(const FxEnv& env, const SynWeapon& w, const ExplosionIn& in) {
	const bool ground = w.hit.effect != NO_EFFECT || w.hit.pooled;
	const bool ownSet = w.unitSet.effect != NO_EFFECT;
	if (!ground && !ownSet && w.shieldSet.effect == NO_EFFECT) return;
	const int64_t key = OwnerBase(env, in.owner) + in.weaponDef;
	if (w.contactSteps > 0 && in.owner >= 0 && !Spaced(env.state.contact, key, env.step, w.contactSteps)) return;
	if (w.shieldSet.effect != NO_EFFECT && in.end.struck == Projectiles::Struck::Shield) {
		Spawn(env, w.shieldSet, in.pos, ThrowDir(env, in), Priority::Hit, 0.0f, in.end);   // off the shield, back to the shooter
		return;
	}
	if (ownSet && StruckUnit(in)) {
		if (w.unitSetSteps > 0 && in.owner >= 0 && !Spaced(env.state.contact, key, env.step, w.unitSetSteps)) return;
		float dx = 0, dz = 0;
		TowardsAttacker(env, in.owner, in.pos, dx, dz);
		const Vec3 dir = w.throws ? ThrowDir(env, in) : Vec3{dx, env.config.core.confirm_dir_y, dz};
		Spawn(env, w.unitSet, in.pos, dir, Priority::Hit, 0.0f, in.end);
		return;
	}
	if (!ground) return;
	// without a set of its own the unit's confirmation stands in for the hit
	if (!ownSet && w.unitHitTier >= 0 && env.world.unitsNear(env.world.ctx, in.pos, env.config.core.unit_hit_sphere)) return;
	Spawn(env, w.hit, in.pos, HitDir(env, w, in), Priority::Hit, 0.0f, in.end);
}

void ParityMark(const FxEnv& env, int32_t weaponDef, const Vec3& pos, float size, float lifeS, float cutoff = 0.0f) {
	if (!Mapped(env.config, "Explosion", "Scorch")) return;
	Scorch e;
	e.weaponDef = weaponDef;
	e.pos = {pos.x, 0, pos.z};           // the Lua message has no height
	e.size = size;
	e.lifeS = lifeS;
	e.cutoff = cutoff;
	e.source = ScorchSource::Parity;
	env.out.Raise(e);
}

// WVFX-*-001 R11: a hash of step and position; true also for the first mark and for one far from the last
bool Gate(const FxEnv& env, const GatedPuff& g, int32_t weaponDef, const Vec3& pos) {
	const float sum = F(env.step) * F(GATE_F) + std::floor(pos.x) * F(GATE_X) + std::floor(pos.z) * F(GATE_Z);
	const float h = DetMath::Mod(sum, F(GATE_MOD)) / F(GATE_MOD);
	const bool known = weaponDef < static_cast<int32_t>(env.state.hasGated.size());
	const bool last = known && env.state.hasGated[weaponDef] != 0;
	bool far = false;
	if (last) {
		const float dx = pos.x - env.state.lastGated[weaponDef].x;
		const float dz = pos.z - env.state.lastGated[weaponDef].z;
		far = dx * dx + dz * dz > g.radius * g.radius;
	}
	if (!(h < g.gate || far || !last)) return false;
	if (known) {
		env.state.lastGated[weaponDef] = pos;
		env.state.hasGated[weaponDef] = 1;
	}
	return true;
}

// fx_core: the ground puff of a gated impact on land. Its scorch is the weapon's own (ScorchAsk)
void GroundPuff(const FxEnv& env, const SynWeapon& w, const ExplosionIn& in) {
	const GatedPuff& g = w.gated;
	if (!g.on || !Gate(env, g, in.weaponDef, in.pos)) return;
	const float ground = env.world.groundHeight(env.world.ctx, in.pos.x, in.pos.z);
	if (!(ground > 0 && in.pos.y - ground < g.radius + env.config.core.gate_land_slack)) return;   // land, no air burst
	// PARITY:lua Projectile.lua:520-526, TerrainTypes.lua FXImpact: the ground's dust is for an impact on the ground alone. A unit, a
	// building, a prop or a shield has none
	if (in.end.struck == Projectiles::Struck::Nothing && in.end.cause != Projectiles::EndCause::InPlace)
		Spawn(env, g.puff, {in.pos.x, ground, in.pos.z}, UP, Priority::Hit);
}

// WVFX-BEAM-001 R7: a beam end on land leaves a mark at the class's interval, and only when the end has moved the class's distance since the last
// one; none on water, in the air (a shield, an air unit) or for a class without the row. The size is within the class's range by a place hash.
void BeamScorchMark(const FxEnv& env, const SynWeapon& w, const ExplosionIn& in) {
	const BeamScorch& b = w.beamScorch;
	if (!b.on || in.owner < 0) return;
	const float ground = env.world.groundHeight(env.world.ctx, in.pos.x, in.pos.z);
	if (!(ground > 0 && in.pos.y - ground < env.config.core.gate_land_slack + b.size * 0.5f)) return;
	const int64_t key = OwnerBase(env, in.owner) + in.weaponDef;
	std::vector<BeamLast>& last = env.state.beamMark;
	const auto at = std::lower_bound(last.begin(), last.end(), key, [](const BeamLast& k, int64_t v) { return k.key < v; });
	const bool found = at != last.end() && at->key == key;
	if (found) {
		const float dx = in.pos.x - at->x, dz = in.pos.z - at->z;
		if (env.step - at->step < b.everySteps || dx * dx + dz * dz < b.moveMin * b.moveMin) return;
	}
	if (!Mapped(env.config, "Explosion", "Scorch")) return;
	const float k = DetMath::Mod(in.pos.x * LEAVE_X + in.pos.z * LEAVE_Z + F(env.step), LEAVE_MOD) / LEAVE_MOD;
	// PARITY:lua MicrowaveLaserCollisionBeam01.lua:44-52, faf-re EffectLuaStartupRegistrations.cpp:226: the size is the whole width
	ParityMark(env, in.weaponDef, in.pos, (b.size + b.sizePlus * k) * 0.5f, b.lifeS);
	if (found) *at = {key, env.step, in.pos.x, in.pos.z};
	else last.insert(at, {key, env.step, in.pos.x, in.pos.z});
}

void DepthMark(const FxEnv& env, const SynWeapon& w, const ExplosionIn& in) {
	if (w.depthTier == 0 || !Mapped(env.config, "Explosion", "DepthHit")) return;
	DepthHit e;
	e.pos = in.pos;
	e.tier = w.depthTier;
	e.seen = env.world.seen(env.world.ctx, in.pos);
	env.out.Raise(e);
}

// fx_blasts: the blast core and the classified blast; a beam at most once per weapon and cell in beam_gap_s
void BlastPart(const FxEnv& env, const SynWeapon& w, const ExplosionIn& in) {
	if (w.blastClass == BlastClass::None) return;
	if (w.beamBlast) {
		const float cell = env.config.blast.beam_cell;
		if (!(cell > 0)) return;
		const int64_t key = static_cast<int64_t>(in.weaponDef) * BEAM_KEY_WEAPON
			+ static_cast<int64_t>(std::floor(in.pos.x / cell)) * BEAM_KEY_X
			+ static_cast<int64_t>(std::floor(in.pos.z / cell));
		const int32_t gap = Rate::Every(env.config.blast.beam_gap_s);
		if (!Spaced(env.state.beamBlast, key, env.step, gap)) return;
	}
	Spawn(env, w.blastCore, in.pos, HitDir(env, w, in), Priority::Hit, 0.0f, in.end);
	if (Mapped(env.config, "Explosion", "Blast"))
		ForwardBlast(env, w.blastClass, w.blastFamily, w.faction, in.pos, in.weaponDef);
}

// PARITY:lua Projectile.lua:415-419: a mark for an impact on the terrain or on a unit standing on land. A shield, an air unit, a prop or a
// shot that is struck leaves none, however near the ground (L22067: burns under a low Czar's shield)
void ScorchAsk(const FxEnv& env, const SynWeapon& w, const ExplosionIn& in) {
	using Projectiles::Struck;
	if (in.end.struck != Struck::Nothing && in.end.struck != Struck::GroundUnit) return;
	if (in.end.struck == Struck::Nothing && in.end.cause == Projectiles::EndCause::InPlace) return;   // a burst in the air, as flak (L22245)
	if (!w.scorchWatched || !Take(env, env.state.scorchUsed, env.config.relay.scorch_a_step)) return;
	if (!Mapped(env.config, "Explosion", "Scorch")) return;
	Scorch e;
	e.weaponDef = in.weaponDef;
	e.pos = in.pos;
	e.source = ScorchSource::Explosion;
	e.onGroundUnit = in.onGroundUnit;
	env.out.Raise(e);
}

void ScriptAsk(const FxEnv& env, const SynWeapon& w, const ExplosionIn& in) {
	if (w.script == ScriptTree::None || !Take(env, env.state.scriptUsed, env.config.relay.script_blasts_a_step)) return;
	if (!Mapped(env.config, "Explosion", "ScriptBlast")) return;
	ScriptBlast e;
	e.tree = w.script;
	e.weaponDef = in.weaponDef;
	e.pos = in.pos;
	if (UnitNow shooter; in.owner >= 0 && env.world.unit(env.world.ctx, in.owner, shooter)) e.allyTeam = shooter.allyTeam;
	env.out.Raise(e);
}

template<class T> void RaiseShot(const FxEnv& env, const ProjectileIn& in) {
	T e;
	e.projectile = in.projectile;
	e.weaponDef = in.weaponDef;
	e.owner = in.owner;
	e.pos = in.pos;
	e.vel = in.vel;
	if constexpr (requires { e.quiet; }) e.quiet = in.quiet;
	if constexpr (requires { e.cause; }) e.cause = in.cause;
	e.seen = env.world.seen(env.world.ctx, in.pos);
	env.out.Raise(e);
}

float Ground(const FxEnv& env, float x, float z) { return env.world.groundHeight(env.world.ctx, x, z); }

} // namespace

void InitFx(FxState& s, const FxEventsConfig& config, const FxCapacity& capacity, float scale) {
	const size_t units = static_cast<size_t>(std::max(0, capacity.units));
	const size_t weapons = static_cast<size_t>(std::max(0, capacity.weaponDefs));
	s.budget.Init(config.budget, scale);
	s.lastConfirm.assign(units, -1);
	s.lastGated.assign(weapons, Vec3{});
	s.hasGated.assign(weapons, 0);
	s.contact.clear();
	s.beamBlast.clear();
	s.beamMark.clear();
	s.intercepts = 0;
	s.spawnedTotal = 0;
	s.limitStep = -1;
	s.abilityUsed = s.scriptUsed = s.scorchUsed = s.blastUsed = 0;
	s.building.Init(capacity.units);
	s.slot.Init(s.building);
	s.damaged.Init(capacity.units);
	for (Column<int32_t>& next : s.stateNext) next.Init(s.damaged, -1);
	s.pending.clear();
	s.hideWaits.clear();
	s.hidden.clear();
	s.wrecks = {};
	InitWrecks(s.wrecks, capacity.features);
	s.strategic = {};
}

void ForgetBeamEffects(const FxEnv& env, int32_t unit) {
	if (unit < 0 || (env.state.contact.empty() && env.state.beamMark.empty())) return;
	const int64_t first = OwnerBase(env, unit), end = OwnerBase(env, static_cast<int64_t>(unit) + 1);
	const auto forget = [&](auto& rows) {
		const auto begin = std::lower_bound(rows.begin(), rows.end(), first, [](const auto& row, int64_t key) { return row.key < key; });
		auto after = begin;
		while (after != rows.end() && after->key < end) ++after;
		if (after != begin) rows.erase(begin, after);
	};
	forget(env.state.contact);
	forget(env.state.beamMark);
}

void StartStep(const FxEnv& env) {
	env.state.budget.NewStep(env.step);
	FreshLimits(env);
	// Effects do not necessarily arrive on the exact prune step.
	if (!env.state.beamBlast.empty() && env.step % Rate::Every(PRUNE_BEAMS_S) == 0) {
		const int32_t gap = Rate::Every(env.config.blast.beam_gap_s);
		std::erase_if(env.state.beamBlast, [&](const KeyStep& k) { return env.step - k.step > gap; });
	}
	if (env.step % Rate::Every(env.config.core.scale_send_s) == 0) {
		Scale e;
		e.scale = env.state.budget.ScaleValue();
		env.out.Raise(e);
	}
}

// KT1 hot
bool Spawn(const FxEnv& env, const EffectRef& effect, const Vec3& pos, const Vec3& dir, Priority priority, float length, Projectiles::HitEnd end, bool capped) {
	if (effect.pooled || effect.effect == NO_EFFECT) return false;   // no budget request
	if (!(capped ? env.state.budget.Admit(priority) : env.state.budget.AdmitUncapped(priority))) return false;
	const bool low = priority == Priority::Hit && env.state.budget.ScaleValue() < 1 && effect.lowEffect != NO_EFFECT;
	++env.state.spawnedTotal;
	env.out.spawns.push_back({low ? effect.lowEffect : effect.effect, pos, dir, length, priority, end});
	return true;
}

bool Intercept(const FxEnv& env, const Vec3& pos, const Vec3* from) {
	++env.state.intercepts;
	DepthIntercept e;
	e.pos = pos;
	if (from != nullptr) {
		e.from = *from;
		e.hasFrom = 1;
	}
	e.seen = env.world.seen(env.world.ctx, pos);
	env.out.Raise(e);
	return true;
}

Vec3 ThrowDir(const FxEnv& env, const ExplosionIn& in) {
	using Projectiles::Struck;
	Vec3 d = in.dir;
	if (!Normalise(d)) return UP;
	const Struck struck = in.end.struck;
	if (in.pos.y > UNDER_WATER_Y) {
		if (struck == Struck::AirUnit) return {-d.x, -d.y, -d.z};     // nothing below it to throw into
		if (struck == Struck::GroundUnit || struck == Struck::Feature || struck == Struck::Shield) {
			// the struck face is not known: DESIGN, it faces the shooter. The steeper the shot, the less it goes back
			const float flat = std::sqrt(d.x * d.x + d.z * d.z);
			float dx = 0, dz = 0;
			TowardsAttacker(env, in.owner, in.pos, dx, dz);
			Vec3 back = {dx * flat, env.config.core.confirm_dir_y, dz * flat};
			if (dx == 0 && dz == 0) back = {-d.x, env.config.core.confirm_dir_y, -d.z};     // the shooter is gone
			return Normalise(back) ? back : UP;
		}
	}
	const Vec3 n = SurfaceNormal(env, in.pos);
	const float into = Dot(d, n);
	Vec3 out = {d.x + n.x * (THROW_LIFT - into), d.y + n.y * (THROW_LIFT - into), d.z + n.z * (THROW_LIFT - into)};
	return Normalise(out) ? out : UP;
}

void OnExplosion(const FxEnv& env, const ExplosionIn& in) {
	if (in.weaponDef < 0) return;
	if (in.shot >= 0) {
		std::vector<ObjectHit>& hits = env.state.objectHits;
		if (!hits.empty() && hits.back().step != env.step) hits.clear();
		hits.push_back({in.shot, env.step, in.pos});
	}
	if (in.weaponDef < static_cast<int32_t>(env.defs.weapons.size())) {
		const SynWeapon& w = env.defs.weapons[in.weaponDef];
		HitSet(env, w, in);
		if (w.decal) ParityMark(env, in.weaponDef, in.pos, w.decalSize, w.decalLife, w.decalCut);
		GroundPuff(env, w, in);
		BeamScorchMark(env, w, in);
		DepthMark(env, w, in);
		BlastPart(env, w, in);
		ScorchAsk(env, w, in);
		ScriptAsk(env, w, in);
	}
	if (Mapped(env.config, "Explosion", "Impact")) {
		Impact e;
		e.weaponDef = in.weaponDef;
		e.owner = in.owner;
		e.pos = in.pos;
		e.seen = env.world.seen(env.world.ctx, in.pos);
		env.out.Raise(e);
	}
}

void OnShieldStruck(const FxEnv& env, const ShieldStruckIn& in) {
	if (in.weaponDef < 0 || in.weaponDef >= static_cast<int32_t>(env.defs.weapons.size())) return;
	const SynWeapon& w = env.defs.weapons[in.weaponDef];
	if (w.shieldSet.effect == NO_EFFECT) return;
	ExplosionIn hit;
	hit.weaponDef = in.weaponDef;
	hit.owner = in.owner;
	hit.pos = in.pos;
	hit.dir = in.dir;
	hit.end = {Projectiles::Struck::Shield, Projectiles::EndCause::Struck};
	HitSet(env, w, hit);
}

void OnShotRemoved(const FxEnv& env, int32_t weaponDef, const Vec3& pos) {
	if (weaponDef < 0 || weaponDef >= static_cast<int32_t>(env.defs.weapons.size())) return;
	Spawn(env, env.defs.weapons[weaponDef].hit, pos, UP, Priority::Hit, 0.0f,
		{Projectiles::Struck::Nothing, Projectiles::EndCause::Removed});
}

void OnProjectileCreated(const FxEnv& env, const ProjectileIn& in) {
	if (in.weaponDef < 0) return;
	if (Mapped(env.config, "ProjectileCreated", "ShotStart")) RaiseShot<ShotStart>(env, in);
	if (in.weaponDef >= static_cast<int32_t>(env.defs.weapons.size())) return;
	if (!env.defs.weapons[in.weaponDef].depthLaunch || !Mapped(env.config, "ProjectileCreated", "DepthLaunch")) return;
	DepthLaunch e;
	e.projectile = in.projectile;
	e.weaponDef = in.weaponDef;
	e.pos = in.pos;
	e.seen = env.world.seen(env.world.ctx, in.pos);
	env.out.Raise(e);
}

void OnProjectileDestroyed(const FxEnv& env, const ProjectileIn& in) {
	if (in.weaponDef < 0 || !Mapped(env.config, "ProjectileDestroyed", "ShotEnd")) return;
	ProjectileIn end = in;
	for (const ObjectHit& hit : env.state.objectHits)
		if (hit.projectile == in.projectile && hit.step == env.step) end.pos = hit.pos;     // the last one, for a shot that pierces
	RaiseShot<ShotEnd>(env, end);
}

bool ForwardBlast(const FxEnv& env, BlastClass cls, BlastFamily family, Faction faction, const Vec3& pos, int32_t weaponDef) {
	if (!Take(env, env.state.blastUsed, env.config.relay.blasts_a_step)) return false;
	Blast e;
	e.cls = cls;
	e.family = family;
	e.faction = faction;
	e.weaponDef = weaponDef;
	e.pos = pos;
	e.seen = env.world.seen(env.world.ctx, pos);
	env.out.Raise(e);
	return true;
}

bool RelayTeleport(const FxEnv& env, Teleport event) {
	if (event.kind < TeleportKind::Start || event.kind > TeleportKind::Cancel) return false;
	if (!Take(env, env.state.abilityUsed, env.config.relay.ability_events_a_step)) return false;
	event.from.y = Ground(env, event.from.x, event.from.z);
	event.to.y = Ground(env, event.to.x, event.to.z);
	event.seenFrom = env.world.seen(env.world.ctx, event.from);
	event.seenTo = env.world.seen(env.world.ctx, event.to);
	UnitNow now;
	if (event.allyTeam < 0 && env.world.unit(env.world.ctx, event.unit, now)) event.allyTeam = now.allyTeam;
	env.out.Raise(event);
	return true;
}

// outside ability_events_a_step: pads send every step, and a Fire or Cancel must not be the one that is dropped
bool RelayTeleportPad(const FxEnv& env, TeleportPad event) {
	if (event.kind < TeleportPadKind::Charge || event.kind > TeleportPadKind::Cancel || event.unit < 0) return false;
	if (event.kind != TeleportPadKind::Cancel && !(event.radius > 0.0f)) return false;
	event.charge = event.charge > 0.0f ? std::min(event.charge, 1.0f) : 0.0f;
	event.from.y = Ground(env, event.from.x, event.from.z);
	event.to.y = Ground(env, event.to.x, event.to.z);
	env.out.Raise(event);
	return true;
}

bool RelayCrash(const FxEnv& env, int32_t unit) {
	if (!Take(env, env.state.abilityUsed, env.config.relay.ability_events_a_step)) return false;
	Crash e;
	e.unit = unit;
	UnitNow now;
	if (env.world.unit(env.world.ctx, unit, now)) {
		e.defId = now.defId;
		// PARITY: lua/defaultunits.lua AirUnit OnKilled: one hit explosion on the hull where it is killed, then it falls
		const DeathConfig& d = env.config.death;
		const int32_t set = env.defs.death.airKillSet;
		if (d.enabled && d.one_timeline && set >= 0 && set < static_cast<int32_t>(env.defs.deathSets.size()))
			Spawn(env, env.defs.deathSets[set], {now.pos.x, now.pos.y + now.box[1] * 0.5f, now.pos.z}, UP, Priority::Death,
				d.bound_xz_factor * (now.box[0] + now.box[2]) / d.map_unit, {}, false);
	}
	env.out.Raise(e);
	return true;
}

bool RelayRemnant(const FxEnv& env, int32_t unit, const Vec3& pos) {
	if (!Take(env, env.state.abilityUsed, env.config.relay.ability_events_a_step)) return false;
	Remnant e;
	e.unit = unit;
	e.pos = pos;
	e.seen = env.world.seen(env.world.ctx, pos);
	env.out.Raise(e);
	return true;
}

bool RelayRemnantBeam(const FxEnv& env, int32_t unit, const Vec3& from, const Vec3& to) {
	if (!Take(env, env.state.abilityUsed, env.config.relay.ability_events_a_step)) return false;
	RemnantBeam e;
	e.unit = unit;
	e.from = from;
	e.to = to;
	e.seen = env.world.seen(env.world.ctx, from) | env.world.seen(env.world.ctx, to);
	env.out.Raise(e);
	return true;
}

bool RelaySacrifice(const FxEnv& env, Sacrifice event) {
	if (!Take(env, env.state.abilityUsed, env.config.relay.ability_events_a_step)) return false;
	event.seen = env.world.seen(env.world.ctx, event.pos);
	UnitNow site;
	if (env.world.unit(env.world.ctx, event.site, site)) {
		event.sitePos = site.pos;
		event.siteRadius = site.radius;
		event.siteHeight = site.height;
		event.seen |= env.world.seen(env.world.ctx, SightPos(site));
	}
	env.out.Raise(event);
	return true;
}

} // namespace KT1::Core::Fx
