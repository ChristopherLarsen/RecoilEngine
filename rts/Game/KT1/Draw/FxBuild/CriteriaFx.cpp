/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 FxBuild: the criteria effects, what happens at once: the flash of a weapon hit, a unit's death (its timed blasts,
// arcs and dying model) and the camera shake (LUA-FREE D15; gfx_criteria_fx.lua Hit and OnDeath, gfx_criteria_shake.lua).
// What the timed events and the plumes do is CriteriaTimed.cpp.

#include "Game/KT1/Draw/FxBuild/CriteriaLogic.h"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace KT1::FxBuild {
namespace {

using Core::Fx::DeathMedium;
using KT1::FxDraw::AddParticle;
using KT1::FxDraw::ParticleAdd;
namespace Fx = Core::Fx;

KT1::FxDraw::ParticlePool& Pool(CriteriaState& s, CriteriaPool p) { return s.pools[static_cast<int>(p)]; }

KT1::FxDraw::Rgba Colour(const float (&rgb)[3], float alpha, float gain = 1.0f) {
	return {rgb[0] * gain, rgb[1] * gain, rgb[2] * gain, alpha};   // DESIGN: red, green, blue
}

// missiles and shells flash smaller and shorter
bool SmallFlash(const Fx::WeaponFx& weapon) {
	const std::string_view cls(weapon.fxClass, std::find(weapon.fxClass, weapon.fxClass + Fx::NAME_LEN, '\0'));
	return cls == "missile" || cls == "shell";
}

void HitCloud(CriteriaState& s, const CriteriaConfig& c, const Fx::Vec3& pos, float radius, float now) {
	for (int32_t i = 0; i < Crit::HIT_PUFFS; i++) {
		ParticleAdd p;
		const float spread = radius * Crit::HIT_PUFF_SPREAD;
		p.pos.x = pos.x + (s.random.Unit() - 0.5f) * spread;   // DESIGN: either way by half
		p.pos.y = pos.y + Crit::HIT_PUFF_LIFT;
		p.pos.z = pos.z + (s.random.Unit() - 0.5f) * spread;   // DESIGN: either way by half
		p.vel = {0.0f, Crit::HIT_PUFF_RISE, 0.0f};
		p.birth = now;
		p.life = Crit::HIT_PUFF_LIFE;
		p.size0 = radius * Crit::HIT_PUFF_SIZE0;
		p.size1 = radius * Crit::HIT_PUFF_SIZE1;
		p.drag = Crit::HIT_PUFF_DRAG;
		p.color = Colour(c.fire_colour, Crit::HIT_PUFF_ALPHA);
		AddParticle(Pool(s, CriteriaPool::Smoke), p);
	}
}

DeathRec RecordOf(const CriteriaConfig& c, const Fx::CriteriaTimingConfig& timing, const Fx::CritDeath& e,
	const Fx::UnitDefFx& def) {
	DeathRec d;
	d.pos = e.pos;
	d.owner.unit = e.unit;
	d.owner.deathStep = e.fxDeathStep;
	d.owner.origin = e.pos;
	d.sight = {e.pos.x, e.pos.y + def.height, e.pos.z};
	d.radius = d.bound = def.radius / timing.map_unit;     // the model radius until real footprints exist
	if (e.mainS >= 0.0f) d.radius = d.bound = e.bound;     // the size its sets were chosen by
	d.sets = e.mainS >= 0.0f;
	d.marks = e.marks;
	d.medium = e.medium == DeathMedium::None ? DeathMedium::Land : e.medium;
	d.structure = def.speed == 0.0f && (def.flags & Fx::UnitDefFlag::CanFly) == 0;
	d.smokes = d.medium == DeathMedium::Land && (def.flags & Fx::UnitDefFlag::AnimatedDeath) == 0;
	d.parts = def.parts > 0 ? def.parts : c.plume_parts;
	d.xsize = def.xsize;
	d.zsize = def.zsize;
	d.chunks.pos = e.pos;
	d.chunks.overWater = d.medium == DeathMedium::Water || e.pos.y < 0.0f;     // the shallows are Land, their water is still water
	d.chunks.heading = e.heading;
	d.chunks.team = e.team;
	d.chunks.faction = def.faction;
	if (e.size[1] > 0.0f) {
		std::copy(std::begin(e.size), std::end(e.size), d.chunks.size);
	} else {     // an event without the box: the footprint and the model's height
		d.chunks.size[0] = static_cast<float>(def.xsize);
		d.chunks.size[1] = def.height / timing.map_unit;
		d.chunks.size[2] = static_cast<float>(def.zsize);
	}
	return d;
}

} // namespace

DeathBand BandOfDeath(const CriteriaConfig& c, float radius, DeathMedium medium) {
	if (medium == DeathMedium::Air) {
		if (radius < c.air_small) return DeathBand::AirSmall;
		return radius > c.air_large ? DeathBand::AirLarge : DeathBand::AirMedium;
	}
	if (medium == DeathMedium::Water) return radius < c.water_small ? DeathBand::WaterSmall : DeathBand::WaterMedium;
	if (radius < c.air_small) return DeathBand::Small;     // the Lua's land limit is the air one's number
	return radius > c.large ? DeathBand::Large : DeathBand::Medium;
}

void DebrisRange(const CriteriaConfig& c, float bound, int32_t& least, int32_t& most) {
	least = static_cast<int32_t>(std::floor(1.0f + c.debris_lo * bound));
	most = std::max(least, static_cast<int32_t>(std::floor(c.debris_hi * bound)));
}

void InitCriteria(CriteriaState& s, CriteriaBook& book, const CriteriaConfig& c) {
	const KT1::FxDraw::ParticlePoolConfig* configs[] = {&c.flash_pool, &c.core_pool, &c.spark_pool, &c.smoke_pool};
	static_assert(std::size(configs) == static_cast<size_t>(CriteriaPool::Count));
	for (size_t i = 0; i < std::size(configs); i++) KT1::FxDraw::InitPool(s.pools[i], *configs[i]);
	s.queue.clear();
	s.dying.clear();
	s.plumes.clear();
	s.chunks.clear();
	s.shake.reset();
	s.random.Seed(1);
	s.frame = 0;
	s.frameDebris = 0;
	s.stats = {};
	book = {};
}

// an orange rim at the flash radius and a white-hot core
void Flash(CriteriaState& s, const CriteriaConfig& c, const Fx::Vec3& pos, float radius, float life, float now,
	float coreShare, float gain) {
	ParticleAdd rim;
	rim.pos = {pos.x, pos.y + radius * Crit::FLASH_LIFT, pos.z};
	rim.birth = now;
	rim.life = life;
	rim.size0 = radius;
	rim.size1 = radius * Crit::RIM_GROWTH;
	rim.color = Colour(c.rim_colour, gain > 0.0f ? Crit::DEATH_RIM_ALPHA : 1.0f);
	AddParticle(Pool(s, CriteriaPool::Flash), rim);
	ParticleAdd core = rim;
	core.size0 = radius * coreShare;
	core.size1 = radius * (coreShare + Crit::CORE_GROWTH);
	core.color = Colour(c.hit_colour, 1.0f, gain > 0.0f ? gain : 1.0f);
	KT1::FxDraw::ParticlePool& cores = Pool(s, CriteriaPool::Core);
	AddParticle(cores.slots.empty() ? Pool(s, CriteriaPool::Flash) : cores, core);
}

void AddShake(CriteriaState& s, const CriteriaEnv& env, const Fx::Vec3& pos, float reach, float strength, float time,
	float now, float floor, bool stack) {
	if (!env.shakeOn || reach <= 0.0f || strength <= 0.0f || time <= 0.0f) return;
	Core::ViewSettings::StartShake(s.shake, {pos, reach, strength, time, now, floor, stack});
	s.stats.shakes++;
}

void OnHit(CriteriaState& s, const CriteriaConfig& c, const ShakeConfig& shake, const Fx::Vec3& pos,
	const Fx::WeaponFx* weapon, const CriteriaEnv& env, float now) {
	s.random.SeedFrom(static_cast<uint32_t>(static_cast<int32_t>(pos.x)), static_cast<uint32_t>(static_cast<int32_t>(pos.z)),
		s.stats.hits);
	float radius = (c.hit_radius_min + (c.hit_radius_max - c.hit_radius_min) * s.random.Unit()) * shake.map_unit;
	float life = c.hit_life_min + (c.hit_life_max - c.hit_life_min) * s.random.Unit();
	if (weapon != nullptr && SmallFlash(*weapon)) {
		radius *= c.hit_scale_radius;
		life *= c.hit_scale_life;
	}
	if (!env.underWater && (weapon == nullptr || (weapon->flags & Fx::WeaponFlag::BallOff) == 0)) {
		Flash(s, c, pos, radius, life, now);
		HitCloud(s, c, pos, radius, now);
	}
	s.stats.hits++;
	if (weapon != nullptr && (weapon->flags & Fx::WeaponFlag::Gauss) != 0)
		AddShake(s, env, pos, shake.gauss_reach, shake.gauss_strength, shake.gauss_time, now);
	if (weapon != nullptr && weapon->hitShakeReachMu > 0.0f)     // the original's per-shell impact shake: stacks
		AddShake(s, env, pos, weapon->hitShakeReachMu, weapon->hitShakeMax, weapon->hitShakeTimeS, now, weapon->hitShakeMin, true);
}

void OnHit(CriteriaState& s, const CriteriaConfig& c, const ShakeConfig& shake, const Fx::Vec3& pos,
	const Fx::WeaponFx* weapon, bool, float now) {
	OnHit(s, c, shake, pos, weapon, CriteriaEnv{}, now);     // the Lua draws a hit on water as one on land
}

void OnDeath(CriteriaState& s, CriteriaBook& book, const CriteriaConfig& c, const Fx::CriteriaTimingConfig& timing,
	const Fx::CritDeath& e, const Fx::UnitDefFx& def, float now) {
	s.stats.deaths++;
	DeathRec d = RecordOf(c, timing, e, def);
	d.id = book.nextDeath++;
	Fx::CriteriaRng rng(e.unit);     // the same numbers as the synced half, which hides the wreck until the main blast
	Fx::DeathChain chain;
	if (e.mainS >= 0.0f) chain.mainS = e.mainS;     // the sets make the blasts; one main blast with their main one
	else chain = Fx::PlanDeathChain(timing, d.radius, d.medium, d.structure, 0.0f, rng);
	const float from = now + chain.delayS;
	for (int32_t i = 0; i < chain.count && i < Fx::CHAIN_MAX; i++)
		s.queue.push_back({from + chain.timesS[i], Timed::Chain, d.id, d.pos, d.radius});
	s.queue.push_back({from + chain.mainS, Timed::Main, d.id, d.pos, d.radius});
	if (chain.count > 0) book.arcs.push_back({d.id, from, from + chain.mainS * c.arc_share, from});
	// a unit with a death animation stands there itself: a second model, at rest, would stick out of the falling one
	if (d.medium == DeathMedium::Land && def.deathAnimS <= 0.0f) {
		const float until = now + chain.delayS + chain.mainS + c.ghost_extra_s;
		const float cull = Crit::GHOST_CULL_RADII * def.radius + def.height;
		s.dying.push_back({e.unit, e.defId, e.team, e.heading, e.pos, cull, now, until});
	}
	for (const Fx::UnitDefFx::DeathShake& ds: def.deathShake)    // the original's scripted death shakes add to the generic one
		if (ds.reachMu > 0.0f)
			AddShake(s, CriteriaEnv{}, d.pos, ds.reachMu, ds.max, ds.timeS, now + ds.delayS, ds.min, true);
	book.deaths.push_back(d);
}

void OnDeath(CriteriaState& s, const CriteriaConfig& c, const Fx::CriteriaTimingConfig& timing, const Fx::CritDeath& e,
	const Fx::UnitDefFx& def, float now) {
	CriteriaBook book;
	OnDeath(s, book, c, timing, e, def, now);
}

void StepCriteria(CriteriaState& s, const CriteriaConfig& c, const ShakeConfig& shake, float now, uint32_t frame,
	std::vector<DeathMarkAsk>& marks) {
	CriteriaBook book;
	book.plumes.resize(s.plumes.size());
	StepCriteria(s, book, c, shake, CriteriaEnv{}, now, frame, marks);
}

float ShakeAmp(const ShakeConfig& c, const Shake& shake, float distance, float age) {
	if (age < 0.0f || age > shake.time) return 0.0f;
	const float reach = shake.reach * c.map_unit;
	if (shake.floor > 0.0f) {     // the original's min-at-radius: a line from the epicentre value to the floor, held beyond
		const float f = std::min(distance / reach, 1.0f);
		return (shake.floor + (shake.strength - shake.floor) * (1.0f - f)) * c.strength_elmos;
	}
	if (distance >= reach) return 0.0f;
	return shake.strength * c.strength_elmos * (1.0f - distance / reach);
}

// The ground distance determines the falloff. The eye height has no effect. Every live shake adds in.
bool CameraOffset(ShakeState& s, const ShakeConfig& c, const Fx::Vec3& camera, float now, Fx::Vec3& offset) {
	offset = {};
	if (!s) return false;
	s.Prune(now);
	bool any = false;
	const float t = now * Crit::SHAKE_RATE;
	for (int i = 0; i < s.Count(); i++) {
		const Shake& k = s.At(i);
		if (!k.Live(now)) continue;
		const float dx = k.pos.x - camera.x, dz = k.pos.z - camera.z;
		const float distance = std::sqrt(dx * dx + dz * dz);
		const float age = now - k.born;
		const float amp = ShakeAmp(c, k, distance, age) * (1.0f - age / k.time);
		if (!(amp > c.threshold)) continue;
		const float radial = amp * std::sin(t * c.wobble[0]);
		const float side = amp * Crit::SHAKE_SIDE_SHARE * std::sin(t * c.wobble[2] + Crit::SHAKE_Z_PHASE);
		const Fx::Vec3 o = Core::ViewSettings::ShakeOffset(dx, dz, distance, radial, side);
		offset.x += o.x;
		offset.y += o.y;
		offset.z += o.z;
		any = true;
	}
	return any;
}

ShakeWrite ShakeStep(ShakeState& s, const ShakeConfig& c, const Fx::Vec3& camera, float now, bool paused,
	bool& shaking, Fx::Vec3& offset, bool ortho, float strength) {
	const bool enabled = !ortho && strength > 0.0f;
	if (paused && enabled) return ShakeWrite::Hold;
	if (!paused && CameraOffset(s, c, camera, now, offset) && enabled) {
		offset.x *= strength;
		offset.z *= strength;
		shaking = true;
		return ShakeWrite::Set;
	}
	if (!shaking) return ShakeWrite::Hold;
	shaking = false;
	offset = {};
	return ShakeWrite::End;
}

void KeepMark(std::vector<DeathMarkAsk>& waiting, const DeathMarkAsk& mark) {
	if (waiting.size() >= Crit::MARKS_WAITING_MAX) waiting.erase(waiting.begin());
	waiting.push_back(mark);
}

} // namespace KT1::FxBuild
