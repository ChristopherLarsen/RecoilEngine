/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core (LUA-FREE S22): see ProjectileState.h. Each function names the cmb_projectiles.lua part it ports; the
// order of every float operation is the Lua's.

#include "Game/KT1/Core/Projectiles/ProjectileState.h"
#include "Game/KT1/Core/Ballistics/Ballistics.h"

namespace KT1::Core::Projectiles {

namespace {

constexpr float TINY = 1e-6f;      // DESIGN: the Lua's 1e-6 guards
constexpr float LEVEL = 1e-3f;     // DESIGN: the Lua's 1e-3 guard of a level heading
constexpr int32_t SINK_TICKS = 8;  // DESIGN: the Lua's 8 ticks at the sink depth
constexpr float LOFT_RATIO = 4.4f; // DESIGN: distance over the arc's height (near the original's)
constexpr float LOFT_MIN = 2.2f;   // DESIGN: the lowest arc, map units
constexpr float LOFT_STEEP = 1.3f; // DESIGN: the steepest launch, radians
constexpr float LOFT_OVER = 2;     // DESIGN: steps of travel within which the top counts as reached
constexpr float TERM_ZIGMU = 1.08f;          // DESIGN (07-018): above this weave (map units) a guided shot shrinks in its terminal phase
constexpr float TERM_BOOST = 0.62f;          // DESIGN (07-018): the terminal turn is (1 + TERM_BOOST * zigMu) times the glide turn

float Length(const V3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
int32_t CountOf(const std::map<int32_t, int32_t>& m, int32_t u) { const auto it = m.find(u); return it == m.end() ? 0 : it->second; }
void Less(std::map<int32_t, int32_t>& m, int32_t u) {
	const int32_t n = std::max(0, CountOf(m, u) - 1);
	if (n > 0) m[u] = n; else m.erase(u);
}
float Signed(World& world) { return world.Random() * 2 - 1; }   // DESIGN: the Lua formula's constant, -1 to 1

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

std::vector<int32_t> ProjectileState::Corridor(int32_t pro, int32_t owner, int32_t target, World& world) {
	std::vector<int32_t> out;
	V3 o, t;
	if (!world.ShotPosition(pro, o) || target == NONE || !world.UnitPosition(target, t)) return out;
	const float dx = t.x - o.x, dz = t.z - o.z;
	const float len = std::sqrt(dx * dx + dz * dz);
	if (len < 1) return out;
	const int32_t ally = world.AllyTeam(owner);
	std::vector<int32_t> near;
	world.UnitsInCylinder((o.x + t.x) / 2, (o.z + t.z) / 2, len / 2 + 16, near);   // DESIGN: the Lua's half way and 16 elmos
	for (const int32_t u : near) {
		if (u == target || u == owner || !world.Passable(u) || world.AllyTeam(u) == ally) continue;
		V3 p;
		if (world.UnitPosition(u, p) && OnCorridor(o.x, o.z, t.x, t.z, p.x, p.z, world.Radius(u))) out.push_back(u);
	}
	return out;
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
	return V3{x, world.Ground(x, z), z};
}

// TargetPos: with `from` (a steered projectile) a unit target is led (CMB-005 v2 R1)
std::optional<V3> ProjectileState::TargetPos(const Flight& f, const V3* from, World& world) {
	if (f.unit == NONE) return f.aim;
	if (f.unit == Flight::DETACHED) return std::nullopt;
	V3 p, v;
	if (!world.UnitValid(f.unit) || world.UnitDead(f.unit) || !world.UnitMid(f.unit, p)) return std::nullopt;
	if (from != nullptr && world.UnitVelocity(f.unit, v) && (v.x != 0 || v.y != 0 || v.z != 0)) {
		const float t = Length(V3{p.x - from->x, p.y - from->y, p.z - from->z}) / specs[f.def].speed;
		p = V3{p.x + v.x * t, p.y + v.y * t, p.z + v.z * t};
	}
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
	const V3 a = ShellLead(tv, p.x, p.z, at, [&](float R, float& steps) {
		const Arc arc = LowArc(trig, v, g, p, V3{p.x + R, at.y, p.z});
		const float th = arc.ok ? arc.theta : trig.pi / 4;   // DESIGN: beyond reach, the 45 degree flight
		steps = R / (v * trig.cos(th));
		return true;
	});
	if (a.x == at.x && a.z == at.z) return;   // not moving: the engine's aim stands
	const Arc arc = LowArc(trig, v, g, p, a);
	if (!arc.ok) return;
	world.SetShotVelocity(pro, V3{arc.hx * v * trig.cos(arc.theta), v * trig.sin(arc.theta), arc.hz * v * trig.cos(arc.theta)});
}

// LeadStraightShot (CMB-021 v1 R1)
void ProjectileState::LeadStraight(int32_t pro, World& world) {
	const int32_t t = world.TargetOf(pro).unit;
	V3 p, pv, at, tv;
	if (t == NONE || !world.UnitValid(t) || !world.ShotPosition(pro, p) || !world.ShotVelocity(pro, pv)) return;
	const float v = Length(pv);
	if (!world.UnitMid(t, at) || v <= 0 || !world.UnitVelocity(t, tv)) return;
	const V3 a = ShellLead(tv, p.x, p.z, at, [v](float R, float& steps) { steps = R / v; return true; });
	if (a.x == at.x && a.z == at.z) return;
	const V3 d{a.x - p.x, a.y - p.y, a.z - p.z};
	const float n = Length(d);
	if (n < 1) return;
	world.SetShotVelocity(pro, V3{d.x / n * v, d.y / n * v, d.z / n * v});
}

// the high-arc launch: the original's arc solve, high root, at the weapon's speed (reduced at short range), led by
// iterating the flight time, then jittered in pitch and heading (PARITY:BAL-ARC, BAL-MV, BAL-LEAD, BAL-FR)
ShellLog ProjectileState::HighShell(int32_t pro, Flight& f, const Spec& w, const V3& p, World& world) {
	namespace B = KT1::Core::Ballistics;
	ShellLog log;
	const std::optional<V3> target = TargetPos(f, nullptr, world);
	if (!target) return log;
	V3 tv;
	const bool moving = f.unit != NONE && w.lead && world.UnitVelocity(f.unit, tv);
	const float g = values.shellGravity;
	const B::Trig bt{trig.sin, trig.cos, trig.atan};
	constexpr int32_t LEAD_ROUNDS = 10;   // PARITY:BAL-LEAD
	constexpr float LEAD_TOL = 3;         // PARITY:BAL-LEAD: 0.1 s, three of our 30 Hz steps
	const B::Aim aim = B::AimShell(bt, B::Vec{p.x, p.y, p.z}, B::Vec{target->x, target->y, target->z},
		moving ? B::Vec{tv.x, tv.y, tv.z} : B::Vec{}, w.speed, w.reduceDist, g, true, moving, LEAD_ROUNDS, LEAD_TOL);
	if (!aim.ok) return log;
	float pitch = aim.pitch, dh = 0;   // dh: the heading jitter, turned onto (hx, hz) with the synced trig
	if (w.randomness > 0) {
		B::Gauss gauss;
		const B::Jitter j = B::FiringJitter(gauss, [&] { return world.Random(); }, pitch, 0, w.randomness);
		pitch = j.pitch;
		dh = j.heading;
		log.spread = true;
	}
	const float c = trig.cos(dh), sn = trig.sin(dh);
	const B::Vec v = B::LaunchVelocity(bt, aim.speed, pitch, aim.hx * c + aim.hz * sn, aim.hz * c - aim.hx * sn);
	world.SetShotGravity(pro, -g);
	f.extraG = g - w.gravity;   // the engine moves shells with the weapon's own gravity; the rest is made up each step
	world.SetShotVelocity(pro, V3{v.x, v.y, v.z});
	log.made = true;
	log.v = aim.speed;
	log.R = B::Len2D(aim.point.x - p.x, aim.point.z - p.z);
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
	const float rise = std::max(len / LOFT_RATIO, LOFT_MIN * values.elmosPerMu);
	const V3 top{p.x + dx / 2, std::max(p.y, t->y) + rise, p.z + dz / 2};
	const float up = top.y - p.y, half = len / 2;
	const float n = std::sqrt(half * half + up * up);
	// the double angle without a library call: cos 2a and sin 2a from the sides
	float c = (half * half - up * up) / (n * n), s = 2 * half * up / (n * n);
	if (c < trig.cos(LOFT_STEEP)) { c = trig.cos(LOFT_STEEP); s = trig.sin(LOFT_STEEP); }
	world.SetShotVelocity(pro, V3{dx / len * speed * c, speed * s, dz / len * speed * c});
	f.apex = top;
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
ShellLog ProjectileState::Created(int32_t pro, int32_t owner, int32_t weapon, int32_t step, World& world) {
	if (weapon < 0 || static_cast<size_t>(weapon) >= specs.size()) return {};
	// A recycled id can arrive before the periodic sweep if a destroy event
	// was missed. Release the previous instance's references before reuse.
	Destroyed(pro, world);
	const Spec& w = specs[weapon];
	if (w.direct) {
		Pass e;
		e.target = world.TargetOf(pro).unit;
		e.list = Corridor(pro, owner, e.target, world);
		passList[pro] = e;
		if (e.target != NONE) { ++pins[e.target]; Refresh(e.target, world); }
		for (const int32_t u : e.list) { ++passes[u]; Refresh(u, world); }
	}
	if (w.low) LeadLow(pro, w, world);
	if (w.straight) LeadStraight(pro, world);
	if (!w.flight) return {};
	Flight f;
	f.def = weapon;
	f.created = step;
	const ShotTarget t = world.TargetOf(pro);
	f.unit = t.unit;
	if (f.unit == NONE) f.aim = t.ground;
	else f.keepLastAim = Ballistics::KeepLastAimAtLaunch(world.UnitAirOrSub(f.unit));   // PARITY:BAL-LOST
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
		if (w.accel > 0 && world.ShotVelocity(pro, v) && Length(v) > w.speed) {
			const float k = w.speed / Length(v);
			world.SetShotVelocity(pro, V3{v.x * k, v.y * k, v.z * k});
		}
		if (w.loft) Loft(pro, f, p, world);
		if (w.vary > 0) Vary(pro, w.vary, world);
	}
	if (w.burst) {   // port 07-032: the aimed height, taken once at launch
		const std::optional<V3> a = TargetPos(f, nullptr, world);
		if (a) {
			const float h = a->y - std::max(world.Ground(a->x, a->z), 0.0f);
			if (h > 0) f.burstAt = h;
		}
	}
	if (const std::optional<V3> a = TargetPos(f, nullptr, world))   // 07-018: the terminal phase is a share of this distance
		f.launchDist = Length(V3{a->x - p.x, a->y - p.y, a->z - p.z});
	flights[pro] = f;
	return log;
}

void ProjectileState::Destroyed(int32_t pro, World& world) {
	EndPass(pro, world);
	flights.erase(pro);
}

void ProjectileState::UnitGone(int32_t unit) {
	if (unit < 0) return;
	for (auto& [id, f] : flights) {
		if (f.unit != unit) continue;
		ReplaceTarget(f, {Flight::DETACHED, {}});
	}
	// An old instance ending later must not restore its cached flag on a
	// replacement unit, or decrement a count belonging to that replacement.
	if (!passes.count(unit) && !pins.count(unit) && !origCollide.count(unit)) return;
	passes.erase(unit);
	pins.erase(unit);
	origCollide.erase(unit);
	for (auto& entry : passList) {
		Pass& pass = entry.second;
		if (pass.target == unit) pass.target = NONE;
		std::erase(pass.list, unit);
	}
}

// a high shell's step: the gravity made up, and what the tests read
void ProjectileState::HighStep(int32_t pro, Flight& f, int32_t step, World& world) {
	V3 v, p;
	if (f.extraG != 0 && world.ShotVelocity(pro, v)) world.SetShotVelocity(pro, V3{v.x, v.y - f.extraG, v.z});
	if (!world.ShotPosition(pro, p)) return;
	f.peak = std::max(f.peak.value_or(0), (p.y - f.y0) / values.elmosPerMu);
	if (!f.backFrame && step > f.created + 2 && p.y < f.y0) {   // DESIGN: the Lua's 2 steps; back at launch height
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
	// 07-018 terminal shrink, spec-driven only: a flight's own weave (SetWeave, a split torpedo's) is its caller's to decay.
	// At or below TERM_ZIGMU there is jitter only, no shrink and no boost (categorical).
	const float zigMu = !f.zig && mu > 0 ? w.zig / mu : 0;
	const float distToAim = Length(V3{aim.x - at.x, aim.y - at.y, aim.z - at.z});
	// while climbing to the apex Steer aims at the apex, not the target: distances to it say nothing about the terminal
	// share, so nothing latches (or shrinks) until the apex is passed and the aim is the target again (07-018 review 1)
	const bool climbing = f.apex.has_value();
	const bool wasTerminal = f.terminal;
	if (!f.terminal && !climbing && zigMu > TERM_ZIGMU && w.termFrac > 0 && f.launchDist > 0 && distToAim <= w.termFrac * f.launchDist)
		f.terminal = true;
	const bool latched = f.terminal && !wasTerminal;
	const float effZig = f.terminal && !climbing && !f.zig ? zig * w.termMult : zig;
	if (zig <= 0 || every <= 0) {
		f.nextZig.reset();
		f.off = {};
	} else if (!f.nextZig || step >= *f.nextZig || latched) {
		f.off.x = Signed(world) * effZig;
		f.off.y = Signed(world) * effZig;
		f.off.z = Signed(world) * effZig;
		f.nextZig = step > INT32_MAX - every ? INT32_MAX : step + every;
		if (torp) f.off.y = 0;   // a water-phase torpedo weaves sideways only (CMB-022 v2 R9)
		++f.offsets;
	}
	const float s = ZigScale(effZig, distToAim);   // the original's blend: min(distance / max, 1)
	V3 p = aim;
	if (zig > 0 && every > 0 && distToAim > TINY) {   // PARITY:BAL-ZIGZAG: one top-speed second ahead toward the aim, plus the offset
		const float ahead = (w.top > 0 ? w.top : w.speed) * static_cast<float>(values.stepsPerSecond);
		const float k = ahead / distToAim;
		const float base = at.y + (aim.y - at.y) * k;
		p = V3{at.x + (aim.x - at.x) * k + f.off.x * s, base + f.off.y * s, at.z + (aim.z - at.z) * k + f.off.z * s};
		const float clear = Ballistics::ZIGZAG_FLOOR_CLEAR * mu;
		p.y = std::max(p.y, std::min(base, world.Ground(at.x, at.z) + clear));
		if (!(w.under || torp)) p.y = std::max(p.y, std::min(base, clear));   // water surface at y 0
	}
	const float gy = world.Ground(p.x, p.z);   // R3: clearance at the aim point; the ground rule wins
	if (w.under && !torp) p.y = Ballistics::ClampAimUnderwater(p.y / mu, 0) * mu;   // PARITY:BAL-WATER: 0.25 below the surface
	p.y = std::max(p.y, gy + values.groundClearance);
	f.lastAim = V3{aim.x / mu, aim.y / mu, aim.z / mu};
	f.lastOff = V3{f.off.x * s / mu, f.off.y * s / mu, f.off.z * s / mu};
	const float look = speed * 2 * static_cast<float>(values.stepsPerSecond);   // DESIGN: the Lua's two seconds ahead
	p = ClearAhead(at, p, look, [&](float x, float z) { return world.Ground(x, z) + values.groundClearance; });
	V3 t{p.x - at.x, p.y - at.y, p.z - at.z};
	if (w.under && !torp && at.y < 0) {   // PARITY:BAL-WATER: a steer behind the nose loses its climb
		const Ballistics::Vec sv = Ballistics::SteerUnderwater({t.x, t.y, t.z}, {dir.x, dir.y, dir.z});
		t = V3{sv.x, sv.y, sv.z};
	}
	const float tn = Length(t);
	if (!(tn > TINY)) return dir;
	const V3 u{t.x / tn, t.y / tn, t.z / tn};
	float turn = w.turn > 0 ? w.turn : values.zeroTurn;
	if (w.loft) {   // the turn that lies on the circle through the aim point, so it tightens as the distance closes
		const V3 c{dir.y * u.z - dir.z * u.y, dir.z * u.x - dir.x * u.z, dir.x * u.y - dir.y * u.x};
		turn = std::max(turn, 2 * Length(c) * speed / tn);
	}
	if (f.terminal && !climbing && zigMu > 0) turn *= 1 + TERM_BOOST * zigMu;   // 07-018: raised so the shrunk weave still hits; frequency unchanged
	V3 out = Rotate(trig, dir, u, turn);
	if (w.under && !torp && at.y < 0) {   // PARITY:BAL-WATER: the nose may not carry it through the surface
		const Ballistics::Vec n = Ballistics::FlattenNoseUnderwater({out.x, out.y, out.z}, at.y / mu, 0);
		out = V3{n.x, n.y, n.z};
	}
	return out;
}

void ProjectileState::Steer(int32_t pro, Flight& f, const Spec& w, int32_t step, World& world) {
	V3 at, v;
	if (!world.ShotPosition(pro, at) || !world.ShotVelocity(pro, v)) return;
	float speed = Length(v);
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
	else if (w.accel > 0 && speed < w.top) speed = std::min(w.top, speed + w.accel);
	std::optional<V3> aim = TargetPos(f, &at, world);
	if (!aim && !torp && f.unit != NONE) {   // port 07-027: its target is gone, so it takes the weapon's new one
		const int32_t next = world.Retarget(pro);
		if (next != NONE && next != f.unit) {
			f.unit = next;
			aim = TargetPos(f, &at, world);
			if (aim) f.lost = false;
		}
	}
	if (aim) f.heldAim = *aim;   // PARITY:BAL-LOST: the latch: a lost ground or surface target keeps its last aim
	else if (f.keepLastAim && f.heldAim) aim = f.heldAim;
	if (!aim) f.lost = true;   // R5
	if (f.apex && aim) {   // port 07-017: it climbs to the top of its arc before it goes for the target
		const float ax = f.apex->x - at.x, az = f.apex->z - at.z;
		const bool past = ax * (aim->x - at.x) + az * (aim->z - at.z) <= 0;
		if (past || std::sqrt(ax * ax + az * az) <= LOFT_OVER * speed) f.apex.reset();
		else aim = f.apex;
	}
	if (torp && aim) {
		if (ticks < SINK_TICKS) aim->y = -values.sinkDepth * values.elmosPerMu;
		else if (!(f.unit != NONE && aim->y < -0.5f * values.elmosPerMu)) aim->y = -values.runDepth * values.elmosPerMu;   // DESIGN: the Lua's half map unit
	}
	if (w.under && !torp && at.y < 0) {   // PARITY:BAL-WATER: a shot held under water stays 0.01 below the surface
		const float cy = Ballistics::ClampPosUnderwater(at.y / values.elmosPerMu, 0) * values.elmosPerMu;
		if (cy < at.y) { at.y = cy; world.SetShotPosition(pro, at); }
	}
	const float had = Length(v) > TINY ? Length(v) : speed;
	V3 dir{v.x / had, v.y / had, v.z / had};
	if (torp) dir = f.dir.value_or(V3{1, 0, 0});
	if (!f.lost) dir = AimDirection(f, w, at, dir, *aim, speed, torp, step, world);
	if (torp && f.dirOwn) f.dir = dir;
	world.SetShotVelocity(pro, V3{dir.x * speed, dir.y * speed, dir.z * speed});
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
		if (!world.ShotPosition(pro, p)) { it = flights.erase(it); continue; }   // gone without a call-in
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
		if (steering) Steer(pro, f, w, step, world);
		if (f.burstAt && p.y - std::max(world.Ground(p.x, p.z), 0.0f) >= *f.burstAt) {
			f.burstAt.reset();
			burst.emplace_back(pro, f.created);
		}
	}
	for (const auto& [pro, created] : burst) {
		// An earlier callback may remove another pending object or recycle its ID.
		const auto it = flights.find(pro);
		if (it == flights.end() || it->second.created != created || it->second.burstAt) continue;
		world.Detonate(pro);
	}
}

} // namespace KT1::Core::Projectiles
