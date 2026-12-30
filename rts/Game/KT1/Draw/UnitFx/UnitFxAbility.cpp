/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 UnitFx: teleport, sacrifice and remnant (LUA-FREE D03; gfx_unit_fx.lua OnTele, Depart, Arrive, Line, Column,
// EmitCharging, OnSac, OnRemnant). Their motes are not asked of the budget one by one: one request an event, as the Lua.

#include <algorithm>

#include "Game/KT1/Draw/UnitFx/UnitFxEmit.h"

namespace KT1::UnitFx {
namespace {

using Core::Fx::Faction;
using Core::Fx::Priority;
using Core::Fx::TeleportKind;

KT1::FxDraw::ParticlePool& Glow(UnitFxState& s) { return PoolIn(s, Pool::Glow); }

// evenly round a circle, the i-th of n (from 1)
Vec3 RingDir(int32_t i, int32_t n) {
	const float a = Shape::TAU * static_cast<float>(i) / static_cast<float>(n);
	return {std::cos(a), 0.0f, std::sin(a)};
}

void Column(UnitFxState& s, const Frame& f, const Vec3& at, float life, const Rgb& colour) {
	const TeleportLook& c = f.config.teleport;
	for (int32_t i = 0; i < c.column; i++) {
		const float h = c.column_height * static_cast<float>(i) / static_cast<float>(std::max(c.column - 1, 1));
		const float size = c.column_size * (1.0f - Shape::COLUMN_TAPER * static_cast<float>(i) / static_cast<float>(c.column));
		Mote(Glow(s), Up(at, h), {0.0f, Shape::COLUMN_RISE, 0.0f}, f.time.now, life, size, c.column_size * Shape::COLUMN_END,
			colour, 1.0f);
	}
}

// an implosion: motes on a sphere rushing to the centre
void Depart(UnitFxState& s, const Frame& f, const Env& e, const Vec3& at, const Rgb& colour) {
	const TeleportLook& c = f.config.teleport;
	for (int32_t i = 0; i < c.depart_motes; i++) {
		const float a = s.random.Unit() * Shape::TAU;
		const float tilt = (s.random.Unit() - Shape::DEPART_TILT_LOW) * Shape::PI * Shape::DEPART_TILT;
		const Vec3 d{std::cos(a) * std::cos(tilt), std::sin(tilt), std::sin(a) * std::cos(tilt)};
		const float r = c.depart_radius * (Shape::DEPART_NEAR + Shape::DEPART_RANGE * s.random.Unit());
		const float speed = r / c.depart_life;
		Mote(Glow(s), {at.x + d.x * r, at.y + Shape::DEPART_LIFT + d.y * r, at.z + d.z * r},
			{-d.x * speed, -d.y * speed, -d.z * speed}, f.time.now, c.depart_life, c.depart_size, c.depart_size * Shape::DEPART_END,
			colour, 1.0f);
	}
	Column(s, f, at, c.depart_life, colour);
	Count(e, &Counters::departs);
}

// a ground ring as wide as the arrival reach, sparks and a column
void Arrive(UnitFxState& s, const Frame& f, const Env& e, const Vec3& at, float reach, const Rgb& colour) {
	const TeleportLook& c = f.config.teleport;
	const float speed = std::max(c.arrive_min_radius, reach) / c.arrive_life;
	for (int32_t i = 1; i <= c.arrive_ring; i++) {
		const Vec3 d = RingDir(i, c.arrive_ring);
		Mote(Glow(s), Up(at, Shape::RING_LIFT), {d.x * speed, 0.0f, d.z * speed}, f.time.now, c.arrive_life, c.arrive_size,
			c.arrive_size * Shape::RING_END, colour, 1.0f);
	}
	const Recipe& spark = e.book->arriveSpark;
	const Pool plain = Pool::Spark;
	for (int32_t i = 0; i < c.arrive_sparks && !spark.parts.empty(); i++) {
		const Part& p = spark.parts[0];
		const float a = s.random.Unit() * Shape::TAU;
		const float up = Shape::SPARK_UP + Shape::SPARK_UP_VAR * s.random.Unit();
		const float v = p.spread * (Shape::SPARK_SPEED + Shape::SPARK_SPEED_VAR * s.random.Unit());
		const Pool pool = Made(s, p.sprite) ? p.sprite : plain;
		Mote(PoolIn(s, pool), Up(at, Shape::SPARK_LIFT), {std::cos(a) * v, up * v, std::sin(a) * v}, f.time.now, p.life, p.size0,
			p.size1, colour, p.alpha, p.gravity, p.drag);
	}
	Column(s, f, at, c.arrive_life, colour);
	Count(e, &Counters::arrivals);
}

// the faint line between the two points, for the owner's side
void Line(UnitFxState& s, const Frame& f, const Env& e, const Vec3& from, const Vec3& to, const Rgb& colour) {
	const TeleportLook& c = f.config.teleport;
	for (int32_t i = 0; i < c.line_dots; i++) {
		const float t = c.line_dots > 1 ? static_cast<float>(i) / static_cast<float>(c.line_dots - 1) : 0.0f;
		const Vec3 p{from.x + (to.x - from.x) * t, from.y + Shape::LINE_LIFT + (to.y - from.y) * t, from.z + (to.z - from.z) * t};
		Mote(Glow(s), p, {}, f.time.now, c.line_life, c.line_size, c.line_size, colour, c.line_alpha);
	}
	Count(e, &Counters::lines);
}

std::vector<Teleporting>::iterator Charge(UnitFxState& s, int32_t unit) {
	return std::find_if(s.teleports.begin(), s.teleports.end(), [unit](const Teleporting& t) { return t.unit == unit; });
}

void StartCharge(UnitFxState& s, const Frame& f, const Env& e, const Core::Fx::Teleport& m, bool depart, bool arrive, bool allied) {
	if (static_cast<int32_t>(s.teleports.size()) >= f.config.teleport.max_charging) {
		// Unannounced warnings are private and yield their slots to ordinary charges.
		if (!depart) return;
		const auto pending = std::find_if(s.teleports.begin(), s.teleports.end(), [](const Teleporting& t) { return t.AwaitingWarning(); });
		if (pending == s.teleports.end()) return CountSkip(e, Skip::Cap);
		s.teleports.erase(pending);
	}
	// Never retain an unseen origin. For a local warning the unit is only a retirement key.
	s.teleports.push_back({m.unit, depart ? m.from : Vec3{}, m.to, f.time.now, std::max(Shape::TELEPORT_MIN_S, m.value),
		TimeOfStep(f.time.step), arrive, allied, !depart, 0.0f});
	if (depart) Count(e, &Counters::charges);
}

// motes drawn in on a tightening ring and a rising glow
void ChargePulse(UnitFxState& s, const Frame& f, const Env& e, const UnitNow& u, float progress) {
	const TeleportLook& c = f.config.teleport;
	const float p = std::clamp(progress, 0.0f, 1.0f);
	const float radius = c.charge_radius0 + (c.charge_radius1 - c.charge_radius0) * p;
	const float k = Shape::CHARGE_LOW + Shape::CHARGE_GAIN * p;
	const Rgb colour = Energy(f, u.TeleportFaction());
	for (int32_t i = 0; i < c.charge_motes; i++) {
		const float a = s.random.Unit() * Shape::TAU;
		const float speed = radius / c.charge_life;
		Mote(Glow(s), {u.pos.x + std::cos(a) * radius, u.pos.y + Shape::CHARGE_LIFT, u.pos.z + std::sin(a) * radius},
			{-std::cos(a) * speed, Shape::CHARGE_RISE, -std::sin(a) * speed}, f.time.now, c.charge_life, c.charge_size,
			c.charge_size * Shape::CHARGE_END, colour, c.charge_alpha * k);
	}
	const float every = Core::Rate::Seconds(Core::Rate::Every(c.charge_every_s));
	Mote(Glow(s), Up(u.pos, Shape::CHARGE_GLOW_LIFT), {0.0f, Shape::CHARGE_GLOW_RISE, 0.0f}, f.time.now,
		every * Shape::CHARGE_GLOW_LIVES, c.charge_glow * k, c.charge_glow * k, colour, Shape::CHARGE_GLOW_ALPHA * k);
	Count(e, &Counters::chargeMotes, static_cast<uint32_t>(c.charge_motes));
}

} // namespace

void OnTeleport(UnitFxState& s, const Frame& f, const Env& e, const Core::Fx::Teleport& m, Faction faction, bool allied) {
	// Every event supersedes the previous charge, even with rendering switched off.
	const auto old = Charge(s, m.unit);
	if (old != s.teleports.end()) s.teleports.erase(old);
	if (m.kind == TeleportKind::Cancel) return;
	if (!Made(s, Pool::Glow)) return;
	if (!e.gates.Open(Gate::Abilities)) return CountClosed(e, Gate::Abilities);
	const bool own = f.fullView || allied;     // the owner's side sees both ends and the line
	const bool depart = own || Core::Fx::Sees(m.seenFrom, e.allyTeam, f.fullView);
	const bool arrive = own || Core::Fx::Sees(m.seenTo, e.allyTeam, f.fullView);
	if (!depart && !arrive) return CountSkip(e, Skip::Los);
	// PARITY: EffectUtilities.lua:1069-1084 creates a separate emitter at the destination.
	if (m.kind == TeleportKind::Start) return StartCharge(s, f, e, m, depart, arrive, allied);
	if (!AdmitOrSkip(e, Priority::State)) return;
	const Rgb colour = Energy(f, faction);
	Reseed(s, Seed::Teleport, depart ? m.unit : 0, f.time.step);
	if (depart) Depart(s, f, e, m.from, colour);
	if (arrive) Arrive(s, f, e, m.to, m.value, colour);
	if (own) Line(s, f, e, m.from, m.to, colour);
}

void EmitTeleports(UnitFxState& s, const Frame& f, const Env& e) {
	for (size_t i = 0; i < s.teleports.size();) {
		Teleporting& t = s.teleports[i];
		UnitNow u;
		u.pos = t.from;
		const bool known = t.destinationOnly || e.world.unit == nullptr || e.world.unit(e.world.ctx, t.unit, u);
		if (!known || f.time.now > t.start + t.seconds + Shape::TELEPORT_AFTER_S) {
			s.teleports.erase(s.teleports.begin() + static_cast<std::ptrdiff_t>(i));
			continue;
		}
		const bool enabled = e.gates.Open(Gate::Abilities);
		if (enabled && !t.destinationOnly && f.time.step >= StepOfTime(t.next) &&
			(f.fullView || (e.world.unit != nullptr ? u.visible : SeenAt(f, e, t.from)))) {
			t.next = TimeOfStep(f.time.step + Core::Rate::Every(f.config.teleport.charge_every_s));
			Reseed(s, Seed::Teleport, t.unit, f.time.step);
			ChargePulse(s, f, e, u, (f.time.now - t.start) / t.seconds);
		}
		// PARITY (EffectUtilities PlayTeleportChargingEffects): the destination's charge effects start at 0.4 of the total time
		// (teleport.lua sets teleDelay = 0.4 * time), the source's at once
		// A visible destination at the start can be under fog by the first pulse. Allies keep both ends.
		if (enabled && t.seeTo && f.time.now >= t.start + Shape::TELEPORT_DEST_AT * t.seconds &&
			f.time.step >= StepOfTime(t.nextTo) && (t.allied || SeenAt(f, e, t.to))) {
			// Stats().charges becomes public at the first permitted pulse. Only then advance nextTo.
			if (t.AwaitingWarning()) Count(e, &Counters::charges);
			t.nextTo = TimeOfStep(f.time.step + Core::Rate::Every(f.config.teleport.charge_every_s));
			Reseed(s, Seed::Teleport, t.destinationOnly ? 0 : t.unit, f.time.step);
			UnitNow d = u;
			d.pos = t.to;
			ChargePulse(s, f, e, d, (f.time.now - t.start) / t.seconds);
		}
		i++;
	}
}

// the engineer comes apart into build coloured motes flowing into the site; a band flashes at its new height
void OnSacrifice(UnitFxState& s, const Frame& f, const Env& e, const Core::Fx::Sacrifice& m, bool seen) {
	if (!Made(s, Pool::Glow)) return;
	if (!e.gates.Open(Gate::Abilities)) return CountClosed(e, Gate::Abilities);
	if (!seen) return CountSkip(e, Skip::Los);
	if (!AdmitOrSkip(e, Priority::State)) return;
	const MoteLook& c = f.config.sacrifice;
	const Rgb colour{f.config.build_rgb[0], f.config.build_rgb[1], f.config.build_rgb[2]};
	const bool known = m.siteHeight > 0.0f || m.siteRadius > 0.0f;
	const float h = known ? m.siteHeight : Shape::SAC_DEFAULT, rad = known ? m.siteRadius : Shape::SAC_DEFAULT;
	Reseed(s, Seed::Sacrifice, m.engineer, f.time.step);
	for (int32_t i = 0; i < c.motes; i++) {
		const float a = s.random.Unit() * Shape::TAU;
		const float ox = std::cos(a) * c.spread * s.random.Unit();
		const float oy = Shape::SAC_LOW + Shape::SAC_RANGE * s.random.Unit();
		const float oz = std::sin(a) * c.spread * s.random.Unit();
		const float life = c.life * (Shape::SAC_LIFE + Shape::SAC_LIFE_VAR * s.random.Unit());
		const Vec3 from{m.pos.x + ox, m.pos.y + oy, m.pos.z + oz};
		const Vec3 to{m.sitePos.x + std::cos(a) * rad * Shape::SAC_TARGET, m.sitePos.y + h * m.after * Shape::SAC_TOP,
			m.sitePos.z + std::sin(a) * rad * Shape::SAC_TARGET};
		Mote(Glow(s), from, {(to.x - from.x) / life, (to.y - from.y) / life, (to.z - from.z) / life}, f.time.now, life, c.size,
			c.size * Shape::SAC_MOTE_END, colour, c.alpha);
	}
	const float ringY = m.sitePos.y + h * m.after, born = f.time.now + c.life * Shape::SAC_DELAY;
	for (int32_t i = 1; i <= c.ring; i++) {
		const Vec3 d = RingDir(i, c.ring);
		Mote(Glow(s), {m.sitePos.x + d.x * rad, ringY, m.sitePos.z + d.z * rad},
			{d.x * Shape::SAC_RING_SPEED, 0.0f, d.z * Shape::SAC_RING_SPEED}, born, c.ring_life, c.ring_size,
			c.ring_size * Shape::SAC_RING_END, colour, c.alpha);
	}
	const Pool flash = Made(s, Pool::SpriteFlash) ? Pool::SpriteFlash : Pool::Glow;
	Mote(PoolIn(s, flash), {m.sitePos.x, ringY, m.sitePos.z}, {}, born, c.ring_life, c.flash, c.flash * Shape::SAC_FLASH_END,
		colour, Shape::SAC_FLASH_ALPHA);
	Count(e, &Counters::sacrifices);
}

// motes rise out of the ground into a short ring at the remnant
void OnRemnant(UnitFxState& s, const Frame& f, const Env& e, const Core::Fx::Remnant& m) {
	if (!Made(s, Pool::Glow)) return;
	if (!e.gates.Open(Gate::Abilities)) return CountClosed(e, Gate::Abilities);
	if (!Core::Fx::Sees(m.seen, e.allyTeam, f.fullView)) return CountSkip(e, Skip::Los);
	if (!AdmitOrSkip(e, Priority::State)) return;
	const MoteLook& c = f.config.remnant;
	const Rgb colour{c.rgb[0], c.rgb[1], c.rgb[2]};
	Reseed(s, Seed::Remnant, m.unit, f.time.step);
	for (int32_t i = 0; i < c.motes; i++) {
		const float a = s.random.Unit() * Shape::TAU;
		const float r = c.spread * s.random.Unit();
		const float life = c.life * (Shape::REMNANT_LIFE + Shape::REMNANT_LIFE_VAR * s.random.Unit());
		const float rise = c.rise / life * (Shape::REMNANT_RISE + Shape::REMNANT_RISE_VAR * s.random.Unit());
		Mote(Glow(s), {m.pos.x + std::cos(a) * r, m.pos.y, m.pos.z + std::sin(a) * r},
			{-std::cos(a) * r * Shape::REMNANT_IN / life, rise, -std::sin(a) * r * Shape::REMNANT_IN / life}, f.time.now, life,
			c.size, c.size * Shape::REMNANT_MOTE_END, colour, c.alpha);
	}
	const float born = f.time.now + c.life * Shape::REMNANT_RING_DELAY;
	for (int32_t i = 1; i <= c.ring; i++) {
		const Vec3 d = RingDir(i, c.ring);
		Mote(Glow(s), {m.pos.x + d.x * c.spread, m.pos.y + Shape::REMNANT_RING_LIFT, m.pos.z + d.z * c.spread},
			{d.x * Shape::REMNANT_RING_SPEED, 0.0f, d.z * Shape::REMNANT_RING_SPEED}, born, c.ring_life, c.ring_size,
			c.ring_size * Shape::REMNANT_RING_END, colour, c.alpha);
	}
	Count(e, &Counters::remnants);
}

} // namespace KT1::UnitFx
