/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 UnitFx: falling aircraft, charge glows at barrel tips and damage over time ticks (LUA-FREE D03; gfx_unit_fx.lua
// OnCrash, EmitFalling, OnCharge, OnChargeFire, EmitCharges, OnDotTick).

#include <algorithm>
#include <cmath>

#include "Game/KT1/Draw/UnitFx/UnitFxEmit.h"

namespace KT1::UnitFx {
namespace {

using Core::Fx::Priority;
using Core::Fx::Tier;

std::vector<Charging>::iterator ChargeOf(UnitFxState& s, int32_t unit, int32_t weapon) {
	return std::find_if(s.charging.begin(), s.charging.end(),
		[unit, weapon](const Charging& c) { return c.unit == unit && c.weapon == weapon; });
}

Tier TierOf(const Env& e, int32_t unit, int32_t weapon) {
	return e.world.weaponTier != nullptr ? e.world.weaponTier(e.world.ctx, unit, weapon) : Tier::S;
}

// the glow's full size and colour; false: this weapon gathers without a light
bool LookOf(const Frame& f, const Env& e, const Charging& c, const UnitNow& u, ChargeLook& out) {
	if (e.world.charge != nullptr) return e.world.charge(e.world.ctx, c.unit, c.weapon, out) && out.size > 0.0f;
	out = {ChargeSize(f.config.charge, 1.0f, TierOf(e, c.unit, c.weapon)), Energy(f, u.faction)};
	return true;
}

// light drawn in from all round: a mote starts at the rim and ends in the middle
void Gather(UnitFxState& s, const Frame& f, const Env& e, const Vec3& at, const ChargeLook& own, float alpha) {
	if (e.world.charge == nullptr) return;
	const float turn = Shape::TAU * s.random.Unit(), rise = 2.0f * s.random.Unit() - 1.0f, flat = std::sqrt(1.0f - rise * rise);
	const float reach = own.size * Shape::GATHER_REACH, speed = -reach / Shape::GATHER_S;
	const Vec3 dir = {std::cos(turn) * flat, rise, std::sin(turn) * flat};
	const Vec3 from = {at.x + dir.x * reach, at.y + dir.y * reach, at.z + dir.z * reach};
	Mote(PoolIn(s, Pool::Glow), from, {dir.x * speed, dir.y * speed, dir.z * speed}, f.time.now, Shape::GATHER_S,
		own.size * Shape::GATHER_SIZE, own.size * Shape::GATHER_END, own.colour, alpha);
}

// the barrel tip now; false: not known, nothing is drawn
bool Muzzle(const Env& e, const Charging& c, Vec3& out) {
	out = c.muzzle;
	return e.world.muzzle == nullptr || e.world.muzzle(e.world.ctx, c.unit, c.weapon, out);
}

void Trail(UnitFxState& s, const Frame& f, const Env& e, const Falling& fall, const UnitNow& u) {
	const DetailBand detail = DetailOf(f.config, u.dist, u.icon, e.fullOpen, e.anyOpen);
	const int32_t tick = f.time.step - StepOfTime(fall.next);     // `next` holds when it started to fall
	for (const Part& p : e.book->crashTrail.parts) {
		if (tick % p.every != 0 || detail == DetailBand::None || (detail == DetailBand::Half && p.secondary)) continue;
		if (!Admit(e, Priority::State)) continue;
		// DESIGN: the step doubled keeps the two pools' seeds apart
		Reseed(s, Seed::Falling, fall.unit, f.time.step * 2 + static_cast<int32_t>(p.pool));
		EmitPart(s, f, p, u.pos, PartColour(f, u.faction, p), u.size);
		Count(e, &Counters::trail);
	}
}

// one charge's glow; false: it has faded and goes
bool Glow(UnitFxState& s, const Frame& f, const Env& e, const Charging& c, const UnitNow& u) {
	const ChargeGlowLook& look = f.config.charge;
	const float stopped = Core::Rate::Seconds(std::max(f.time.step - StepOfTime(c.last), 0));
	const float fade = ChargeFade(look, stopped);
	if (fade <= 0.0f) return false;
	Vec3 at;
	ChargeLook own;
	if (!LookOf(f, e, c, u, own) || !Muzzle(e, c, at)) return true;
	float alpha = look.alpha * fade;
	Reseed(s, Seed::Charge, c.unit * Core::Fx::CHARGE_WEAPONS + c.weapon, f.time.step);
	if (c.progress >= look.flicker_from) alpha *= 1.0f - look.flicker * s.random.Unit();
	const float size = own.size * (look.size_at_zero + (1.0f - look.size_at_zero) * std::clamp(c.progress, 0.0f, 1.0f));
	Mote(PoolIn(s, Pool::Glow), at, {}, f.time.now, Shape::CHARGE_GLOW_STEPS * Core::Rate::StepSeconds(), size, size,
		own.colour, alpha);
	if (stopped <= look.stall_s && c.progress < look.flicker_from) Gather(s, f, e, at, own, alpha);
	Count(e, &Counters::chargeGlows);
	return true;
}

void Tick(UnitFxState& s, const Frame& f, const Env& e, const Vec3& at, Core::Fx::Faction faction) {
	for (const Part& p : e.book->dotTick.parts) {
		const Rgb colour = PartColour(f, faction, p);
		for (int32_t i = 0; i < p.count; i++) EmitPart(s, f, p, at, colour, 1.0f);
	}
}

} // namespace

float ChargeSize(const ChargeGlowLook& c, float progress, Tier tier) {
	const float p = std::clamp(progress, 0.0f, 1.0f);
	const int i = std::clamp(static_cast<int>(tier), 0, static_cast<int>(Tier::Count) - 1);
	return c.size * c.tier_factor[i] * (c.size_at_zero + (1.0f - c.size_at_zero) * p);
}

float ChargeFade(const ChargeGlowLook& c, float stoppedFor) {
	if (stoppedFor <= c.stall_s) return 1.0f;
	return std::max(0.0f, 1.0f - (stoppedFor - c.stall_s) / c.fade_s);
}

void OnCrash(UnitFxState& s, const Frame& f, const Env& e, const Core::Fx::Crash& m) {
	if (!Made(s, Pool::Glow)) return;
	const Falling fall{m.unit, TimeOfStep(f.time.step)};
	const auto old = std::find_if(s.falling.begin(), s.falling.end(), [&m](const Falling& x) { return x.unit == m.unit; });
	if (old != s.falling.end()) *old = fall;
	else s.falling.push_back(fall);
	Count(e, &Counters::crashes);
}

void EmitFalling(UnitFxState& s, const Frame& f, const Env& e) {
	for (size_t i = 0; i < s.falling.size();) {
		UnitNow u;
		if (e.world.unit == nullptr || !e.world.unit(e.world.ctx, s.falling[i].unit, u)) {     // gone
			s.falling.erase(s.falling.begin() + static_cast<std::ptrdiff_t>(i));
			continue;
		}
		if (e.gates.Open(Gate::Damage) && (f.fullView || u.visible)) Trail(s, f, e, s.falling[i], u);
		i++;
	}
}

void OnCharge(UnitFxState& s, const Frame& f, const Core::TimedRules::ChargeProgress& m, const Vec3& muzzle) {
	auto c = ChargeOf(s, m.unit, m.weapon);
	if (c == s.charging.end()) c = s.charging.insert(s.charging.end(), Charging{m.unit, m.weapon, 0.0f, 0.0f, -1.0f, muzzle});
	c->progress = m.progress;
	c->last = TimeOfStep(f.time.step);
	c->muzzle = muzzle;
}

// the glow collapses into the muzzle flash
void OnChargeFired(UnitFxState& s, const Frame& f, const Env& e, const Core::TimedRules::ChargeFired& m) {
	const auto it = ChargeOf(s, m.unit, m.weapon);
	if (it == s.charging.end()) return;
	const Charging c = *it;
	s.charging.erase(it);
	if (!Made(s, Pool::Glow) || !e.gates.Open(Gate::Abilities)) return;
	UnitNow u;
	if (e.world.unit != nullptr && !e.world.unit(e.world.ctx, c.unit, u)) return;
	if (!f.fullView && !u.visible) return;
	Vec3 at;
	ChargeLook own;
	if (!LookOf(f, e, c, u, own) || !Muzzle(e, c, at)) return;
	Mote(PoolIn(s, Pool::Glow), at, {}, f.time.now, f.config.charge.collapse_life, own.size, own.size * Shape::CHARGE_COLLAPSE_END,
		own.colour, 1.0f);
	Count(e, &Counters::chargeFires);
}

void EmitCharges(UnitFxState& s, const Frame& f, const Env& e) {
	if (!Made(s, Pool::Glow)) return;
	for (size_t i = 0; i < s.charging.size();) {
		const Charging& c = s.charging[i];
		UnitNow u;
		bool keep = e.world.unit == nullptr || e.world.unit(e.world.ctx, c.unit, u);
		if (keep && e.gates.Open(Gate::Abilities) && (f.fullView || u.visible) && !u.icon) keep = Glow(s, f, e, c, u);
		if (keep) i++;
		else s.charging.erase(s.charging.begin() + static_cast<std::ptrdiff_t>(i));
	}
}

// a flare on the unit hit, or at a few points of the area
void OnDotTick(UnitFxState& s, const Frame& f, const Env& e, const Core::Damage::DotTick& m, const Vec3& at) {
	if (!Made(s, Pool::Glow) || !e.gates.Open(Gate::Damage)) return;
	const uint32_t step = static_cast<uint32_t>(f.time.step);
	if (step != s.dotFrame) {
		s.dotFrame = step;
		s.dotTicksThisFrame = 0;
	}
	if (s.dotTicksThisFrame >= f.config.dot_ticks_a_frame) return;
	const bool single = m.unit >= 0;
	Vec3 centre = at;
	Core::Fx::Faction faction = Core::Fx::Faction::Human;
	if (single && e.world.unit != nullptr) {
		UnitNow u;
		if (!e.world.unit(e.world.ctx, m.unit, u)) return;     // unit gone
		if (!f.fullView && !u.visible) return;
		const float height = u.height > 0.0f ? u.height : Shape::DOT_HEIGHT;
		centre = Up(u.pos, height * Shape::DOT_LIFT);
		faction = u.faction;
	}
	if (!SeenAt(f, e, centre)) return;
	s.dotTicksThisFrame++;
	Reseed(s, Seed::Dot, single ? m.unit : s.dotTicksThisFrame, f.time.step);
	const int32_t points = single ? 1 : f.config.dot_area_points;
	for (int32_t i = 1; i <= points; i++) {
		Vec3 p = centre;
		if (points > 1) {
			const float a = Shape::TAU * static_cast<float>(i) / static_cast<float>(points) + s.random.Unit();
			const float r = m.radius * Shape::DOT_AREA * s.random.Unit();
			p = {centre.x + std::cos(a) * r, 0.0f, centre.z + std::sin(a) * r};
			p.y = GroundAt(e, p.x, p.z) + Shape::DOT_AREA_LIFT;
			if (!SeenAt(f, e, p)) continue;
		}
		Tick(s, f, e, p, faction);
	}
	Count(e, &Counters::dotTicks);
}

} // namespace KT1::UnitFx
