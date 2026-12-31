/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core (LUA-FREE S22): see ProjectileState.h. Each function names the cmb_projectiles.lua part it ports; the
// order of every float operation is the Lua's.

#include "Game/KT1/Core/Projectiles/ProjectileState.h"

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Core/Projectiles/FiringSpread.h"

namespace KT1::Core::Projectiles {

namespace {

constexpr float TINY = 1e-6f;      // DESIGN: the Lua's 1e-6 guards
constexpr float LEVEL = 1e-3f;     // DESIGN: the Lua's 1e-3 guard of a level heading
constexpr int32_t SINK_TICKS = 8;  // DESIGN: the Lua's 8 ticks at the sink depth
constexpr float LOFT_RATIO = 4.4f; // DESIGN: distance over the arc's height (near the original's)
constexpr float LOFT_MIN = 2.2f;   // DESIGN: the lowest arc, map units
constexpr float LOFT_STEEP = 1.3f; // DESIGN: the steepest launch, radians
constexpr int32_t LOFT_OVER = 2;   // DESIGN: steps of travel, at 30 a second, within which the top counts as reached
constexpr int32_t RISE_WAIT = 2;   // DESIGN: the Lua's 2 steps, at 30 a second, before a shell can be back at its launch height

bool ByUnit() { return (Move::matchSpeed.ruleDirect & Move::RULE_DEATHS) != 0; }   // a unit's end looks at its own passes, not at every one
float Length(const V3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
int32_t CountOf(const std::map<int32_t, int32_t>& m, int32_t u) { const auto it = m.find(u); return it == m.end() ? 0 : it->second; }
void Less(std::map<int32_t, int32_t>& m, int32_t u) {
	const int32_t n = std::max(0, CountOf(m, u) - 1);
	if (n > 0) m[u] = n; else m.erase(u);
}
float Signed(World& world) { return world.Random() * 2 - 1; }   // DESIGN: the Lua formula's constant, -1 to 1
float Draw(const Drawn& d, World& world) { return d.range > 0 ? d.value + Signed(world) * d.range : d.value; }

} // namespace

// Refresh(u)
void ProjectileState::Refresh(int32_t u, World& world) {
	if (!world.UnitValid(u)) { passes.erase(u); pins.erase(u); origCollide.erase(u); return; }
	const auto orig = origCollide.find(u);
	if (WantCollide(CountOf(passes, u), CountOf(pins, u))) {
		if (orig != origCollide.end()) world.SetCollides(u, orig->second);
		if (CountOf(passes, u) == 0 && CountOf(pins, u) == 0) origCollide.erase(u);
	} else {
		if (orig == origCollide.end()) origCollide[u] = world.Collides(u);
		world.SetCollides(u, false);
	}
}

void ProjectileState::EndPass(int32_t pro, World& world) {
	const auto it = passList.find(pro);
	if (it == passList.end()) return;
	const Pass e = std::move(it->second);
	passList.erase(it);
	if (e.target != NONE) { Less(pins, e.target); Refresh(e.target, world); }
	for (const int32_t u : e.list) { Less(passes, u); Refresh(u, world); }
}

// GroundPoint (CMB-005 v3 R6): the one-shot snapshot, the draws in X, Y, Z order (port 07-021)
std::optional<V3> ProjectileState::GroundPoint(const Spec& w, const Flight& f, World& world) {
	const float margin = w.groundMargin >= 0 ? w.groundMargin * values.elmosPerMu : values.groundPointMargin * values.elmosPerMu;
	if (f.unit != NONE) {
		V3 p;
		if (!world.UnitPosition(f.unit, p)) return std::nullopt;
		const float spread = w.groundSpread >= 0 ? w.groundSpread : values.groundPointSpreadUnit;
		float sx = 0, sy = 0, sz = 0, cy = 0, cz = 0;
		world.UnitBox(f.unit, sx, sy, sz, cy, cz);
		if (cy < 0) { sy = sy + cy; cy = 0; }   // no aim below the surface part of the hitbox
		sx = sx + margin;
		sz = sz + margin;
		const float dx = sx * (world.Random() - 0.5f) * spread;
		const float dy = (sy + margin) * (world.Random() - 0.5f) * spread + sy / 2 + cy;
		const float dz = sz * (world.Random() - 0.5f) * spread + cz;
		const float a = world.Heading(f.unit) / 32768 * trig.pi;   // DESIGN: engine headings, half a turn is 32768
		const float ca = trig.cos(a), sa = trig.sin(a);
		return V3{p.x + dx * ca + dz * sa, p.y + dy, p.z - dx * sa + dz * ca};
	}
	if (!f.aim) return std::nullopt;
	const float spread = w.groundSpread >= 0 ? w.groundSpread : values.groundPointSpreadGround;
	const float x = f.aim->x + (world.Random() - 0.5f) * spread * (1 + margin);
	const float z = f.aim->z + (world.Random() - 0.5f) * spread * (1 + margin);
	const float ground = world.Ground(x, z);
	return V3{x, w.waterFace ? std::max(ground, 0.0f) : ground, z};   // PARITY: a point attack on water aims at its face
}

// TargetPos: with `from` (a steered projectile) a unit target is led (CMB-005 v2 R1), unless its projectile
// does not lead: that one flies at where the target is now (DS-000165)
std::optional<V3> ProjectileState::TargetPos(const Flight& f, const V3* from, World& world) {
	if (f.unit == NONE) return f.aim;
	if (f.unit == Flight::DETACHED) return std::nullopt;
	V3 p, v;
	if (!world.UnitValid(f.unit) || world.UnitDead(f.unit) || !world.UnitMid(f.unit, p)) return std::nullopt;
	const Spec& w = specs[f.def];
	if (from != nullptr && w.guidedLead && world.UnitVelocity(f.unit, v)) p = GuidedLead(*from, p, v, f.top.value_or(w.top > 0 ? w.top : w.speed));
	return p;
}

// LeadLowShell (CMB-021 v1 R2)
void ProjectileState::LeadLow(int32_t pro, const Spec& w, World& world) {
	const int32_t t = world.TargetOf(pro).unit;
	V3 p, pv, at, tv;
	if (t == NONE || !world.UnitValid(t) || !world.ShotPosition(pro, p) || !world.ShotVelocity(pro, pv)) return;
	const float g = w.gravity;
	if (!(g > 0)) return;
	const float v = Length(pv);
	if (!world.UnitMid(t, at) || v <= 0 || !world.UnitVelocity(t, tv)) return;
	// PARITY:BAL-MV: the gun aims with its weapon's speed; a shot whose own speed differs (CCannon drew it) flies long or short
	const float aimed = w.speedRandom > 0 ? ShortShotSpeed(w.speed, Length(V3{at.x - p.x, at.y - p.y, at.z - p.z}), w.reduceDist) : v;
	const V3 a = ShellLead(tv, p.x, p.z, at, [&](float R, float& steps) {
		const Arc arc = LowArc(trig, aimed, g, p, V3{p.x + R, at.y, p.z});
		const float th = arc.ok ? arc.theta : trig.pi / 4;   // DESIGN: beyond reach, the 45 degree flight
		steps = R / (aimed * trig.cos(th));
		return true;
	});
	if (a.x == at.x && a.z == at.z) return;   // not moving: the engine's aim stands
	const Arc arc = LowArc(trig, aimed, g, p, a);
	if (!arc.ok) return;
	world.SetShotVelocity(pro, V3{arc.hx * v * trig.cos(arc.theta), v * trig.sin(arc.theta), arc.hz * v * trig.cos(arc.theta)});
}

// PARITY:BAL-MV (RUnitBlueprint.cpp:1055-1057): the speed a shot that gains its own leaves with: its weapon's, less at a near target
float ProjectileState::GainingLaunch(int32_t pro, const Spec& w, World& world) {
	const ShotTarget t = world.TargetOf(pro);
	V3 p, at;
	if (!(w.reduceDist > 0) || !world.ShotPosition(pro, p)) return w.speed;
	if (t.unit != NONE) { if (!world.UnitValid(t.unit) || !world.UnitMid(t.unit, at)) return w.speed; }
	else if (t.ground) at = *t.ground;
	else return w.speed;
	return ShortShotSpeed(w.speed, Length(V3{at.x - p.x, at.y - p.y, at.z - p.z}), w.reduceDist);
}

// LeadStraightShot (CMB-021 v1 R1)
void ProjectileState::LeadStraight(int32_t pro, const Spec& w, World& world) {
	const int32_t t = world.TargetOf(pro).unit;
	V3 p, pv, at, tv;
	if (t == NONE || !world.UnitValid(t) || !world.ShotPosition(pro, p) || !world.ShotVelocity(pro, pv)) return;
	const float v = Length(pv);
	if (!world.UnitMid(t, at) || v <= 0 || !world.UnitVelocity(t, tv)) return;
	// PARITY: faf-re ai/CAimManipulator.cpp:1043-1048: the gun leads by the speed the shot leaves with, whatever it gains on its way
	const float aimed = w.push ? std::min(v, GainingLaunch(pro, w, world)) : v;
	const V3 a = ShellLead(tv, p.x, p.z, at, [aimed](float R, float& steps) { steps = R / aimed; return true; });
	if (a.x == at.x && a.z == at.z) return;
	const V3 d{a.x - p.x, a.y - p.y, a.z - p.z};
	const float n = Length(d);
	if (n < 1) return;
	world.SetShotVelocity(pro, V3{d.x / n * v, d.y / n * v, d.z / n * v});
}

// the high-arc launch (CMB-014 v4 R2, R3): the weapon's speed on the higher arc. Out of reach the shot keeps the engine's launch
// and draws nothing
ShellLog ProjectileState::HighShell(int32_t pro, Flight& f, const Spec& w, const V3& p, World& world) {
	ShellLog log;
	const std::optional<V3> target = TargetPos(f, nullptr, world);
	if (!target) return log;
	const float g = values.shellGravity;
	V3 tv;
	if (f.unit == NONE || !w.lead || !world.UnitVelocity(f.unit, tv)) tv = V3{};
	const ShellAim aim = AimHighShell(trig, p, *target, tv, w.speed, w.reduceDist, g, static_cast<float>(values.stepsPerTick));
	if (!aim.ok) return log;
	// PARITY:BAL-MV: the shot's own speed varies, and its short-shot rule reads the straight distance to where the target is now
	float v = DrawSpeed(trig, w.speed, w.speedRandom, [&world] { return world.Random(); });
	v = ShortShotSpeed(v, Length(V3{target->x - p.x, target->y - p.y, target->z - p.z}), w.reduceDist);
	const float flat = v * trig.cos(aim.pitch);
	V3 vel{aim.hx * flat, v * trig.sin(aim.pitch), aim.hz * flat};
	// a fixed spread radius takes the place of the weapon's own randomness; the distance is to where the target is now, without lead
	const float dx = target->x - p.x, dz = target->z - p.z;
	const float degrees = w.fixedSpread > 0 ? FixedSpreadDegrees(w.fixedSpread, std::sqrt(dx * dx + dz * dz)) : w.randomness;
	if (degrees > 0) {   // DS-000166
		const NormalPair n = DrawNormals(trig, [&world] { return world.Random(); });
		const float sigma = degrees * trig.pi / 180;   // DESIGN: degrees to radians
		vel = JitterLaunch(trig, vel, n.first * sigma, n.second * sigma);
	}
	world.SetShotGravity(pro, -g);
	f.extraG = g - w.gravity;   // the engine moves shells with the weapon's own gravity; the rest is made up each step
	world.SetShotVelocity(pro, vel);
	log.made = true;
	log.v = v;
	log.R = std::sqrt((aim.point.x - p.x) * (aim.point.x - p.x) + (aim.point.z - p.z) * (aim.point.z - p.z));
	log.from = p;
	log.aimX = aim.point.x;
	log.aimZ = aim.point.z;
	return log;
}

// a lofted launch: two circular arcs, up to the top half way and down to the target. The launch elevation is twice the
// elevation of the top seen from the launch point, which is the arc that arrives there level.
void ProjectileState::Loft(int32_t pro, Flight& f, const V3& p, World& world) {
	const std::optional<V3> t = TargetPos(f, nullptr, world);
	V3 v;
	if (!t || !world.ShotVelocity(pro, v)) return;
	const float dx = t->x - p.x, dz = t->z - p.z;
	const float len = std::sqrt(dx * dx + dz * dz), speed = Length(v);
	if (!(len > 1) || !(speed > TINY)) return;
	float rise = std::max(len / LOFT_RATIO, LOFT_MIN * values.elmosPerMu);
	// PARITY: lua.nx2 lua/terranprojectiles.lua HeightDistanceFactorRange, MinHeightRange: each Human missile climbs to its own height
	if (specs[f.def].loftRandom > 0) rise *= 1 + Signed(world) * specs[f.def].loftRandom;
	const V3 top{p.x + dx / 2, std::max(p.y, t->y) + rise, p.z + dz / 2};
	const float up = top.y - p.y, half = len / 2;
	const float n = std::sqrt(half * half + up * up);
	// the double angle without a library call: cos 2a and sin 2a from the sides
	float c = (half * half - up * up) / (n * n), s = 2 * half * up / (n * n);
	if (c < trig.cos(LOFT_STEEP)) { c = trig.cos(LOFT_STEEP); s = trig.sin(LOFT_STEEP); }
	world.SetShotVelocity(pro, V3{dx / len * speed * c, speed * s, dz / len * speed * c});
	f.apex = top;
}

// PARITY:faf TacticalMissileComponent.lua MovementThread: the leg a flight script goes on to when its wait is over
void ProjectileState::NextLeg(int32_t pro, Flight& f, const Spec& w, int32_t step, World& world) {
	const float rate = static_cast<float>(values.stepsPerSecond), degree = trig.pi / 180;   // DESIGN: degrees to radians
	const auto wait = [&](float ticks) {
		f.legEnd = step + WaitSteps(ticks, values.stepsPerTick);
		const int32_t ttl = world.ShotTtl(pro), need = f.legEnd - step + values.stepsPerSecond;   // DESIGN: it outlives its leg by a second
		if (f.leg <= Leg::Boost && ttl >= 0 && ttl < need) world.SetShotTtl(pro, need);
	};
	const float ticksOf = 1 / static_cast<float>(values.stepsPerTick);
	const float weave = values.elmosPerMu > 0 ? w.zig / values.elmosPerMu : 0;
	V3 at, v;
	const std::optional<V3> aim = TargetPos(f, nullptr, world);
	if (!aim || !world.ShotPosition(pro, at) || !world.ShotVelocity(pro, v)) { f.leg = Leg::None; return; }
	const float speed = std::max(Length(v), TINY);
	const V3 to{aim->x - at.x, aim->y - at.y, aim->z - at.z};
	const float top = w.top > 0 ? w.top : w.speed, lastTop = w.climb.endTop > 0 ? w.climb.endTop : top, slower = std::fabs(top - lastTop);
	const float slowing = slower > 0 && w.accel > 0 ? slower / w.accel : 0;   // steps
	const auto last = [&] { return w.climb.endRun > 0 ? w.climb.endRun / lastTop : f.glideLeft * CLIMB_END_SHARE; };   // steps, by the glide as it stands
	const auto glide = [&] {
		f.leg = Leg::Glide;
		if (w.climb.endTop <= 0) { wait((f.glideLeft - last()) * ticksOf); return; }
		// the glide's time is at its top speed: what the slowing down and the last part cover, in that time
		const float over = std::fabs(top * top - lastTop * lastTop) / (2 * std::max(TINY, w.accel));   // DESIGN: kinematics
		const float before = f.glideLeft - (last() * lastTop + over) / top;
		if (before > 0) wait(before * ticksOf);
		else f.legEnd = step;
	};
	const auto lastPart = [&] {
		f.terminal = true;   // the weave's last share, zigzag_terminal_multiplier
		f.turn = (1 + CLIMB_END_TURN * weave) * f.glideTurn;
		f.leg = Leg::End;
		f.legPart = 0;
		wait((last() + rate) * ticksOf);
	};
	switch (f.leg) {
	case Leg::Launch: {
		const float end = Draw(w.climb.angle, world);
		const float high = to.y + std::sqrt(to.x * to.x + to.z * to.z) / std::max(TINY, Draw(w.climb.ratio, world));
		const float rise = std::max(high, Draw(w.climb.least, world));
		const float now = trig.pi / 2 - trig.acos(std::clamp(v.y / speed, -1.0f, 1.0f));
		float steps = 0;
		f.turn = BoostTurn(trig, now, end, rise, top, steps);
		f.leg = Leg::Boost;
		wait(steps * ticksOf + 1);
		return;
	}
	case Leg::Boost: {
		f.glideTurn = GlideTurn(trig, V3{v.x / speed, v.y / speed, v.z / speed}, to, speed, f.accel.value_or(w.accel), top, f.glideLeft);
		const int32_t ttl = static_cast<int32_t>(f.glideLeft) + 3 * values.stepsPerSecond;   // PARITY:faf SetLifetime(glideTime + 3)
		if (world.ShotTtl(pro) >= 0) world.SetShotTtl(pro, ttl);
		if (weave > 1) {   // PARITY:faf MaxZigZagThreshold: a weaver does not hold the arc, it turns harder bit by bit
			f.legPart = 0;
			for (const Ramp& r : CLIMB_RAMPS) if (f.glideLeft > r.over * rate) { f.leg = Leg::Ramp; wait(static_cast<float>(r.wait)); return; }
			f.turn = CLIMB_NO_RAMP * degree / rate;
		} else f.turn = f.glideTurn;
		glide();
		return;
	}
	case Leg::Ramp: {
		const Ramp* r = std::find_if(std::begin(CLIMB_RAMPS), std::end(CLIMB_RAMPS), [&](const Ramp& x) { return f.glideLeft > x.over * rate; });
		if (r == std::end(CLIMB_RAMPS)) { glide(); return; }
		f.turn = r->turn * static_cast<float>(++f.legPart) * degree / rate;
		if (f.legPart < r->count) { wait(static_cast<float>(r->wait)); return; }
		f.glideLeft -= r->over * rate;
		glide();
		return;
	}
	case Leg::Glide:
		if (w.climb.endTop <= 0) { lastPart(); return; }
		if (world.ShotTtl(pro) >= 0) world.SetShotTtl(pro, static_cast<int32_t>(slowing + last()) + 3 * values.stepsPerSecond);   // PARITY:faf SetLifetime(glideTime + 3)
		f.leg = Leg::Slow;
		f.legPart = 0;
		[[fallthrough]];
	case Leg::Slow: {   // PARITY:faf TacticalMissileComponent.lua: SetMaxSpeed every 0.2 s, evenly down to the last speed
		const float done = static_cast<float>(++f.legPart * values.stepsPerTick) * CLIMB_SLOW_TICKS;
		if (done <= slowing) { f.top = top - (top - lastTop) * done / slowing; wait(static_cast<float>(CLIMB_SLOW_WAIT)); return; }
		f.top = lastTop;
		lastPart();
		return;
	}
	case Leg::End:   // it should have hit: down to the ground below
		f.unit = NONE;
		f.aim = f.point = V3{at.x, std::max(world.Ground(at.x, at.z), 0.0f), at.z};
		f.leg = Leg::Late;
		[[fallthrough]];
	case Leg::Late:
		if (f.legPart >= static_cast<int32_t>(std::size(CLIMB_LATE_TURN))) { f.leg = Leg::None; return; }
		f.turn = CLIMB_LATE_TURN[f.legPart++] * degree / rate;
		wait(static_cast<float>(CLIMB_LATE_WAIT));
		return;
	case Leg::None: return;
	}
}

// each shot its own speed and heading, so a salvo spreads out; the steering brings it back onto the target
void ProjectileState::Vary(int32_t pro, float share, World& world) {
	V3 v;
	if (!world.ShotVelocity(pro, v)) return;
	const float speed = Length(v);
	if (!(speed > TINY)) return;
	const float k = 1 + Signed(world) * share;
	const float x = Signed(world) * share * speed;
	const float z = Signed(world) * share * speed;
	world.SetShotVelocity(pro, V3{(v.x + x) * k, v.y * k, (v.z + z) * k});
}

// gadget:ProjectileCreated
ShellLog ProjectileState::Created(int32_t pro, int32_t /*owner*/, int32_t weapon, int32_t step, World& world) {
	if (weapon < 0 || static_cast<size_t>(weapon) >= specs.size()) return {};
	// A recycled id can arrive before the periodic sweep if a destroy event
	// was missed. Release the previous instance's references before reuse.
	Destroyed(pro, world);
	const Spec& w = specs[weapon];
	if (w.direct) {
		Pass e;
		e.target = world.TargetOf(pro).unit;
		// HIT-CORR (owner 2026-12-18: "Match the original, shots hit enemies in their path"): no pass corridor, so an
		// enemy the segment crosses keeps colliding; allies pass on the engine's CollideFriendly. e.list stays empty here
		// and is kept for older saves, whose passes EndPass still undoes.
		passList[pro] = e;
		if (ByUnit()) Passes(pro, e.target);
		if (e.target != NONE) { ++pins[e.target]; Refresh(e.target, world); }
		for (const int32_t u : e.list) { ++passes[u]; Refresh(u, world); }
	}
	if (w.low) LeadLow(pro, w, world);
	if (w.straight) LeadStraight(pro, w, world);
	if (!w.flight) return {};
	Flight f;
	f.def = weapon;
	f.created = step;
	const ShotTarget t = world.TargetOf(pro);
	f.unit = t.unit;
	if (f.unit == NONE) f.aim = t.ground;
	V3 p;
	world.ShotPosition(pro, p);
	f.y0 = p.y;
	if (w.ground) {   // CMB-005 v3 R6: one point, at launch
		const std::optional<V3> a = GroundPoint(w, f, world);
		f.unit = NONE;
		f.aim = a;
		f.point = a;
	}
	ShellLog log;
	if (w.high) log = HighShell(pro, f, w, p, world);
	else {
		V3 v;
		const float launch = w.push ? GainingLaunch(pro, w, world) : w.speed;
		if (w.accel > 0 && world.ShotVelocity(pro, v) && Length(v) > launch) {
			const float k = launch / Length(v);
			world.SetShotVelocity(pro, V3{v.x * k, v.y * k, v.z * k});
			const int32_t ttl = world.ShotTtl(pro);   // DS-000039: keep it long enough to reach the full range
			if (ttl >= 0) world.SetShotTtl(pro, SpedUpTtl(ttl, w));
		}
		if (w.loft && !w.keepLaunch && !w.climb.on) Loft(pro, f, p, world);
		if (w.vary > 0) Vary(pro, w.vary, world);
		// PARITY:engine: drawn once, at launch
		if (w.turnRandom > 0) f.turn = std::max(w.turn + Signed(world) * w.turnRandom, TINY);
		if (w.accelRandom > 0) f.accel = std::max(w.accel + Signed(world) * w.accelRandom, 0.0f);
		if (w.climb.on) {
			f.leg = Leg::Launch;
			f.turn = Draw(w.climb.turn, world);
			float ticks = w.climb.ticks.value;
			if (w.climb.ticks.range > 0) {   // whole ticks, both ends included
				const float most = 2 * w.climb.ticks.range;
				ticks += std::min(most, std::floor(world.Random() * (most + 1))) - w.climb.ticks.range;
			}
			f.legEnd = step + WaitSteps(ticks, values.stepsPerTick);
		}
	}
	if (w.selfDestruct > 0) {   // its countdown ends it, not its flight time
		const int32_t ttl = world.ShotTtl(pro);
		if (ttl >= 0 && ttl <= w.selfDestruct) world.SetShotTtl(pro, w.selfDestruct + 1);
	}
	if (w.burst) {   // port 07-032: the aimed height, taken once at launch
		const std::optional<V3> a = TargetPos(f, nullptr, world);
		if (a) {
			const float h = a->y - std::max(world.Ground(a->x, a->z), 0.0f);
			if (h > 0) f.burstAt = h;
		}
	}
	if (w.loft && f.unit != NONE) f.point = TargetPos(f, nullptr, world);
	flights[pro] = f;
	Followed(pro, f.unit);
	return log;
}

void ProjectileState::Destroyed(int32_t pro, World& world) {
	EndPass(pro, world);
	flights.erase(pro);
}

void ProjectileState::Followed(int32_t pro, int32_t unit) {
	if (unit < 0) return;
	std::vector<int32_t>& list = followers[unit];
	if (list.size() == list.capacity()) {   // before it grows: the flights that ended or turned elsewhere
		std::erase_if(list, [&](int32_t id) {
			const auto it = flights.find(id);
			return it == flights.end() || it->second.unit != unit;
		});
		if (list.size() * 2 > list.capacity()) list.reserve(std::max<size_t>(8, list.capacity() * 2));
	}
	list.push_back(pro);
}

void ProjectileState::FollowedAll() {
	followers.clear();
	for (const auto& [pro, f] : flights) Followed(pro, f.unit);
	passers.clear();
	if (!ByUnit()) return;
	for (const auto& [pro, p] : passList) {
		Passes(pro, p.target);
		for (const int32_t u : p.list) Passes(pro, u);
	}
}

void ProjectileState::Passes(int32_t pro, int32_t unit) {
	if (unit == NONE) return;
	std::vector<int32_t>& list = passers[unit];
	if (list.size() == list.capacity()) {   // before it grows: the passes that ended
		std::erase_if(list, [&](int32_t id) {
			const auto it = passList.find(id);
			return it == passList.end() || (it->second.target != unit && std::find(it->second.list.begin(), it->second.list.end(), unit) == it->second.list.end());
		});
		if (list.size() * 2 > list.capacity()) list.reserve(std::max<size_t>(8, list.capacity() * 2));
	}
	list.push_back(pro);
}

void ProjectileState::UnitGone(int32_t unit) {
	if (unit < 0) return;
	if (const auto known = followers.find(unit); known != followers.end()) {
		for (const int32_t pro : known->second) {
			const auto it = flights.find(pro);
			if (it != flights.end() && it->second.unit == unit) ReplaceTarget(it->second, {Flight::DETACHED, {}});
		}
		followers.erase(known);
	}
	// An old instance ending later must not restore its cached flag on a
	// replacement unit, or decrement a count belonging to that replacement.
	const auto leave = [unit](Pass& pass) {
		if (pass.target == unit) pass.target = NONE;
		std::erase(pass.list, unit);
	};
	const auto mine = passers.extract(unit);
	if (!passes.count(unit) && !pins.count(unit) && !origCollide.count(unit)) return;
	passes.erase(unit);
	pins.erase(unit);
	origCollide.erase(unit);
	if (ByUnit()) {
		if (mine.empty()) return;
		for (const int32_t pro : mine.mapped())
			if (const auto it = passList.find(pro); it != passList.end()) leave(it->second);
	} else for (auto& entry : passList) leave(entry.second);
}

// a high shell's step: the gravity made up, and what the tests read
void ProjectileState::HighStep(int32_t pro, Flight& f, int32_t step, World& world) {
	V3 v, p;
	if (f.extraG != 0 && world.ShotVelocity(pro, v)) world.StepShotVelocity(pro, V3{v.x, v.y - f.extraG, v.z});
	if (!world.ShotPosition(pro, p)) return;
	f.peak = std::max(f.peak.value_or(0), (p.y - f.y0) / values.elmosPerMu);
	if (!f.backFrame && step > f.created + Rate::Of30(RISE_WAIT, values.stepsPerSecond) && p.y < f.y0) {   // back at launch height
		f.backFrame = step;
		f.bx = p.x;
		f.bz = p.z;
	}
}

// R2 to R4 of the steering: the weave, the clearances and the turn; returns the new direction
V3 ProjectileState::AimDirection(Flight& f, const Spec& w, const V3& at, V3 dir, V3 aim, float speed, bool torp, int32_t step,
		World& world) {
	const float zig = f.zig.value_or(w.zig);
	const int32_t every = f.zigEvery.value_or(w.zigEvery);
	const float mu = values.elmosPerMu;
	const float distToAim = Length(V3{aim.x - at.x, aim.y - at.y, aim.z - at.z});
	const float effZig = f.terminal && !f.zig ? zig * w.termMult : zig;   // only a flight script has a last part with a weave of its own (NextLeg)
	if (zig <= 0 || every <= 0) {
		f.nextZig.reset();
		f.off = {};
	} else if (!f.nextZig || step >= *f.nextZig) {
		f.off.x = Signed(world) * effZig;
		f.off.y = Signed(world) * effZig;
		f.off.z = Signed(world) * effZig;
		f.nextZig = step > INT32_MAX - every ? INT32_MAX : step + every;
		if (torp) f.off.y = 0;   // a water-phase torpedo weaves sideways only (CMB-022 v2 R9)
		++f.offsets;
	}
	const float s = ZigScale(effZig, distToAim);
	f.lastAim = V3{aim.x / mu, aim.y / mu, aim.z / mu};
	f.lastOff = V3{f.off.x * s / mu, f.off.y * s / mu, f.off.z * s / mu};
	const bool held = w.under && !torp;
	if (held) aim.y = f.unit == NONE ? values.waterLevel : std::min(aim.y, values.waterLevel);   // a ground aim: the surface above it
	// PARITY:BAL-ZIGZAG: nothing else lifts a guided shot off its line: no clearance over the ground at its aim or on its way
	const float ahead = f.top.value_or(w.top > 0 ? w.top : w.speed) * static_cast<float>(values.stepsPerSecond);
	const bool wet = w.under || torp || at.y < 0;
	V3 p = WeavePoint(at, aim, f.off, effZig, ahead, [&](float x, float z) {
		const float ground = world.Ground(x, z);
		return (wet ? ground : std::max(ground, 0.0f)) + values.groundClearance;
	});
	if (held) p.y = std::min(p.y, values.waterLevel);
	const V3 t{p.x - at.x, p.y - at.y, p.z - at.z};
	const float tn = Length(t);
	if (!(tn > TINY)) return dir;
	V3 u{t.x / tn, t.y / tn, t.z / tn};
	if (w.under && at.y < 0) u = LevelIfBehind(dir, u);
	float turn = f.turn.value_or(w.turn > 0 ? w.turn : values.zeroTurn);
	if (w.loft && !f.turn) {   // the turn that lies on the circle through the aim point, so it tightens as the distance closes
		const V3 c{dir.y * u.z - dir.z * u.y, dir.z * u.x - dir.x * u.z, dir.x * u.y - dir.y * u.x};
		turn = std::max(turn, 2 * Length(c) * speed / std::max(TINY, distToAim));
	}
	return Rotate(trig, dir, u, turn);
}

// PARITY: Projectile.lua OnLostTarget (port 07-027): one tick after its target is gone a shot asks its weapon, once, for the
// target it has now. None: it explodes where it is after `lostLife`. Its launcher dead: it flies on, as nothing answers.
void ProjectileState::LostTarget(int32_t pro, Flight& f, const Spec& w, int32_t step, World& world) {
	if (w.lostLife <= 0 || f.askAt == Flight::ASKED) return;
	if (f.askAt == NONE) f.askAt = step + values.stepsPerTick;
	if (step < f.askAt) return;
	f.askAt = Flight::ASKED;
	if (world.LauncherGone(pro)) return;
	const int32_t next = world.Retarget(pro);
	if (next != NONE && next != f.unit && world.UnitValid(next) && !world.UnitDead(next)) {
		f.unit = next;
		Followed(pro, next);
		f.askAt = NONE;
		return;
	}
	f.endAt = step + w.lostLife;
	const int32_t ttl = world.ShotTtl(pro);
	if (ttl >= 0 && ttl <= w.lostLife) world.SetShotTtl(pro, w.lostLife + 1);   // the end replaces its own, later or sooner
}

void ProjectileState::Steer(int32_t pro, Flight& f, const Spec& w, int32_t step, World& world) {
	V3 at, v;
	if (!world.ShotPosition(pro, at) || !world.ShotVelocity(pro, v)) return;
	float speed = Length(v);
	const float gain = f.accel.value_or(w.accel), top = f.top.value_or(w.top);
	const bool torp = w.water && f.wet && values.hasTorpDrop;   // CMB-022 v2 R8, R9: a dropped torpedo in the water
	const float ticks = torp ? static_cast<float>(step - f.wetFrame) / static_cast<float>(values.stepsPerTick) : 0;
	if (speed > TINY && !(torp && f.dirOwn)) f.dir = V3{v.x / speed, v.y / speed, v.z / speed};
	if (torp && ticks < values.entryStopTicks + 1 && f.dir) {   // the heading held through the entry stop is the horizontal one
		const float h = std::sqrt(f.dir->x * f.dir->x + f.dir->z * f.dir->z);
		if (h > LEVEL) f.dir = V3{f.dir->x / h, 0, f.dir->z / h};
		f.dirOwn = true;
	}
	if (torp) speed = TorpSpeed(ticks, f.airSpeed, values.entryStopTicks, values.ramp, values.elmosPerMu, values.stepsPerSecond, w.speed);
	else if (speed < TINY) speed = w.speed;
	else if (w.accel > 0 && speed < top) speed = std::min(top, speed + gain);
	if (w.loft && f.unit != NONE) {   // PARITY: a lofted missile goes on to where its target last was
		if (const std::optional<V3> now = TargetPos(f, nullptr, world)) f.point = now;
		else { f.unit = NONE; f.aim = f.point; }
	}
	std::optional<V3> aim = TargetPos(f, &at, world);
	if (!aim && f.unit != NONE && (!w.lostInWater || at.y < 0)) {
		LostTarget(pro, f, w, step, world);
		aim = TargetPos(f, &at, world);
	}
	f.lost = !aim;   // R5
	const bool slows = f.lost && f.unit != NONE && w.lostStop > 0;
	if (!slows) f.lostAt = NONE;
	else if (f.lostAt == NONE) f.lostAt = step;
	if (slows) speed = step - f.lostAt >= w.lostStop ? 0 : std::max(0.0f, std::min(Length(v), w.lostTop) - w.lostAccel);
	if (f.apex && aim) {   // port 07-017: it climbs to the top of its arc before it goes for the target
		const float ax = f.apex->x - at.x, az = f.apex->z - at.z;
		const bool past = ax * (aim->x - at.x) + az * (aim->z - at.z) <= 0;
		if (past || std::sqrt(ax * ax + az * az) <= static_cast<float>(Rate::Of30(LOFT_OVER, values.stepsPerSecond)) * speed) f.apex.reset();
		else aim = f.apex;
	}
	if (torp && aim) {
		if (ticks < SINK_TICKS) aim->y = -values.sinkDepth * values.elmosPerMu;
		else if (!(f.unit != NONE && aim->y < -0.5f * values.elmosPerMu)) aim->y = -values.runDepth * values.elmosPerMu;   // DESIGN: the Lua's half map unit
	}
	const float had = Length(v) > TINY ? Length(v) : speed;
	V3 dir = Length(v) > TINY ? V3{v.x / had, v.y / had, v.z / had} : f.dir.value_or(V3{});   // a stopped one keeps its heading
	if (torp) dir = f.dir.value_or(V3{1, 0, 0});
	const V3 nose = dir;
	const bool submerged = w.under && at.y < 0;
	if (!f.lost) dir = AimDirection(f, w, at, dir, *aim, speed, torp, step, world);
	if (submerged) dir = FlattenUnderSurface(dir, at.y, values.elmosPerMu);
	if (torp && f.dirOwn) f.dir = dir;
	// a shot with its own acceleration loses speed in a turn and makes it up again; one without keeps it, as nothing would restore it
	if (!torp && !slows && w.accel > 0) speed = std::min(top, had * TurnKeep(trig, nose, dir, values.stepsPerTick) + gain);
	V3 out{dir.x * speed, dir.y * speed, dir.z * speed};
	const float hold = -UNDER_HOLD_MU * values.elmosPerMu;
	if (submerged) out.y = std::min(out.y, hold - at.y);
	// a stop and the turn level at the water's surface are given; all else changes in flight
	if ((slows && !(speed > 0)) || (torp && step == f.wetFrame)) world.SetShotVelocity(pro, out);
	else world.StepShotVelocity(pro, out, submerged ? hold : NO_CEILING);
	const float clear = at.y - world.Ground(at.x, at.z);
	f.minClear = f.minClear ? std::min(*f.minClear, clear) : clear;
	f.maxDepth = f.maxDepth ? std::max(*f.maxDepth, at.y) : at.y;
}

// gadget:GameFrame: flights ascending projectile id
void ProjectileState::GameFrame(int32_t step, World& world) {
	V3 p;
	if (step % values.sweepSteps == 0) {   // a shot gone without a call-in
		std::vector<int32_t> gone;
		for (const auto& kv : passList) if (!world.ShotPosition(kv.first, p)) gone.push_back(kv.first);
		for (const int32_t pro : gone) EndPass(pro, world);
	}
	std::vector<std::pair<int32_t, int32_t>> burst;    // id and creation step, callbacks run after the walk
	for (auto it = flights.begin(); it != flights.end();) {
		const int32_t pro = it->first;
		Flight& f = it->second;
		// gone without a call-in; or it has hit and stands there fading: steered on, it would fly away from its own explosion
		if (!world.ShotPosition(pro, p) || world.ShotSpent(pro)) { it = flights.erase(it); continue; }
		++it;
		const Spec& w = specs[f.def];
		if (w.high) HighStep(pro, f, step, world);
		bool steering = w.steer;
		if (steering && w.water && !f.wet) {   // CMB-005 v3 R0: guided from its water entry on
			V3 v;
			if (p.y < 0) {
				f.wet = true;
				f.wetFrame = step;
				f.airSpeed = world.ShotVelocity(pro, v) ? Length(v) : 0;   // R8: what the entry stop starts from
			} else {
				steering = false;
			}
		}
		if (steering && f.leg != Leg::None && step >= f.legEnd) NextLeg(pro, f, w, step, world);
		if (steering && w.stageCount > 0) {
			const Spec now = AtAge(w, step - f.created);
			// PARITY: the Arachnid anti-air scripts' SetAcceleration(10 + Random() * 8) and its like (projectiles.nx2 CAAMissileNanite01 to 03, CAANanoDart01, 03, 04)
			if (now.stagedAccel && w.stageAccelRandom > 0 && !f.accel) f.accel = std::max(now.accel + Signed(world) * w.stageAccelRandom, 0.0f);
			Steer(pro, f, now, step, world);
		}
		else if (steering) Steer(pro, f, w, step, world);
		V3 v;
		if (w.push && world.ShotVelocity(pro, v)) {   // PARITY: the original's Acceleration and MaxSpeed hold for unguided shots too
			const float speed = Length(v);
			if (speed > TINY && speed < w.top) {
				const float k = std::min(w.top, speed + w.accel) / speed;
				world.StepShotVelocity(pro, V3{v.x * k, v.y * k, v.z * k});
			}
		}
		if (f.endAt >= 0 && step >= f.endAt) {
			f.endAt = NONE;
			f.burstAt.reset();
			burst.emplace_back(pro, f.created);
			continue;
		}
		if (w.selfDestruct > 0 && step == f.created + w.selfDestruct) {
			f.burstAt.reset();
			f.endAt = NONE;
			burst.emplace_back(pro, f.created);
			continue;
		}
		if (f.burstAt && p.y - std::max(world.Ground(p.x, p.z), 0.0f) >= *f.burstAt) {
			f.burstAt.reset();
			burst.emplace_back(pro, f.created);
		}
	}
	for (const auto& [pro, created] : burst) {
		// An earlier callback may remove another pending object or recycle its ID.
		const auto it = flights.find(pro);
		if (it == flights.end() || it->second.created != created || it->second.burstAt || it->second.endAt >= 0) continue;
		world.Detonate(pro);
	}
}

} // namespace KT1::Core::Projectiles
