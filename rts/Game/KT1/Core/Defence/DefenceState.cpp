/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Defence core (LUA-FREE S22): see DefenceState.h.

#include "Game/KT1/Core/Defence/DefenceState.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "Game/KT1/Core/Projectiles/MeanMove.h"
#include "Game/KT1/Core/Projectiles/SweptHit.h"

namespace KT1::Core::Defence {

void DefenceState::MissileCreated(int32_t projectile, int32_t ally, float health, MissileKind kind) {
	auto at = std::lower_bound(missiles.begin(), missiles.end(), projectile,
		[](const Missile& m, int32_t p) { return m.projectile < p; });
	Missile m{projectile, ally, health, kind};
	m.cap = ShooterCap(health);
	if (at != missiles.end() && at->projectile == projectile) *at = m;
	else missiles.insert(at, m);
}

void DefenceState::MissileGone(int32_t projectile) {
	missiles.erase(std::remove_if(missiles.begin(), missiles.end(),
		[projectile](const Missile& m) { return m.projectile == projectile; }), missiles.end());
	// the id can be given to a new projectile: no interceptor keeps it
	for (Interceptor& i : interceptors) if (i.target == projectile) i.target = NONE;
	for (Defender& d : defenders) for (Gun& g : d.guns) if (g.target == projectile) g.target = NONE;
}

void DefenceState::FlareCreated(int32_t projectile, int32_t ally, int32_t launcher, int32_t weaponDef) {
	auto at = std::lower_bound(flares.begin(), flares.end(), projectile,
		[](const Flare& f, int32_t p) { return f.projectile < p; });
	const Flare f{projectile, ally, launcher, weaponDef, 0};
	if (at != flares.end() && at->projectile == projectile) *at = f;
	else flares.insert(at, f);
}

void DefenceState::FlareGone(int32_t projectile) {
	flares.erase(std::remove_if(flares.begin(), flares.end(),
		[projectile](const Flare& f) { return f.projectile == projectile; }), flares.end());
	for (Missile& m : missiles) if (m.lure == projectile) m.lure = NONE;   // it flies on until its delayed kill
}

void DefenceState::ChargeCreated(int32_t projectile, int32_t ally, int32_t launcher, int32_t weaponDef) {
	auto at = std::lower_bound(charges.begin(), charges.end(), projectile,
		[](const Charge& c, int32_t p) { return c.projectile < p; });
	const Charge c{projectile, ally, launcher, weaponDef, 0};
	if (at != charges.end() && at->projectile == projectile) *at = c;
	else charges.insert(at, c);
}

void DefenceState::ChargeGone(int32_t projectile) {
	charges.erase(std::remove_if(charges.begin(), charges.end(),
		[projectile](const Charge& c) { return c.projectile == projectile; }), charges.end());
	for (Missile& m : missiles) if (m.lure == projectile) m.lure = LURE_LOST;
}

void DefenceState::InterceptorCreated(const Interceptor& i) {
	auto at = std::lower_bound(interceptors.begin(), interceptors.end(), i.projectile,
		[](const Interceptor& x, int32_t p) { return x.projectile < p; });
	if (at != interceptors.end() && at->projectile == i.projectile) *at = i;
	else interceptors.insert(at, i);
}

void DefenceState::InterceptorGone(int32_t projectile) {
	interceptors.erase(std::remove_if(interceptors.begin(), interceptors.end(),
		[projectile](const Interceptor& i) { return i.projectile == projectile; }), interceptors.end());
}

// gadget:UnitCreated: defences[u][n] = { wd, ready = 0 } for each defending weapon (a unit made again starts fresh guns
// only for the weapons it has; the Lua keeps an existing table, then sets each n)
void DefenceState::DefenderCreated(int32_t unit, const std::vector<std::pair<int32_t, int32_t>>& list) {
	Defender* d = nullptr;
	for (const auto& [n, wd] : list) {
		if (wd < 0 || static_cast<size_t>(wd) >= defends.size() || !defends[wd]) continue;
		if (d == nullptr) {
			auto at = std::lower_bound(defenders.begin(), defenders.end(), unit,
				[](const Defender& x, int32_t u) { return x.unit < u; });
			if (at == defenders.end() || at->unit != unit) at = defenders.insert(at, Defender{unit, {}});
			d = &*at;
		}
		auto g = std::lower_bound(d->guns.begin(), d->guns.end(), n, [](const Gun& x, int32_t k) { return x.weapon < k; });
		if (g != d->guns.end() && g->weapon == n) *g = Gun{n, wd, 0};
		else d->guns.insert(g, Gun{n, wd, 0});
	}
}

void DefenceState::DefenderGone(int32_t unit) {
	defenders.erase(std::remove_if(defenders.begin(), defenders.end(),
		[unit](const Defender& d) { return d.unit == unit; }), defenders.end());
	// Pending callbacks can outlive their source. Keep the event and its
	// deadline, but release the unit ID before another unit inherits it.
	for (Missile& m : missiles) {
		if (m.launcher == unit) m.launcher = NONE;
		if (m.returnTo == unit) m.returnTo = NONE;
	}
	for (Flare& f : flares) if (f.launcher == unit) f.launcher = NONE;
	for (Charge& c : charges) if (c.launcher == unit) c.launcher = NONE;
	for (Interceptor& i : interceptors) if (i.launcher == unit) i.launcher = NONE;
}

namespace {

// PARITY:engine a weapon with nothing to shoot at looks for a target once every check interval, not every step; units begin at different steps
bool LooksAt(const DefenceWeapon& w, int32_t unit, int32_t f) { return w.scan <= 1 || (f + unit) % w.scan == 0; }

// calls fn(gun, weapon) for each of the unit's roster guns
template <class State, class Fn>
void EachRoster(State& state, int32_t unit, Fn fn) {
	const auto at = std::lower_bound(state.defenders.begin(), state.defenders.end(), unit, [](const Defender& d, int32_t u) { return d.unit < u; });
	if (at == state.defenders.end() || at->unit != unit) return;
	for (auto& g : at->guns) {
		const DefenceWeapon& w = state.weapons[static_cast<size_t>(g.weaponDef)];
		if (w.roster) fn(g, w);
	}
}

} // namespace

int32_t DefenceState::RosterReady(int32_t unit) const {
	int32_t first = NONE;
	EachRoster(*this, unit, [&](const Gun& g, const DefenceWeapon&) { first = first == NONE ? g.ready : std::min(first, g.ready); });
	return std::max(0, first);
}

void DefenceState::SetRosterReady(int32_t unit, int32_t step) {
	EachRoster(*this, unit, [step](Gun& g, const DefenceWeapon&) { g.ready = step; });
}

bool DefenceState::RosterLooks(int32_t unit, int32_t f) const {
	bool looks = false;
	EachRoster(*this, unit, [&](const Gun&, const DefenceWeapon& w) { looks = looks || LooksAt(w, unit, f); });
	return looks;
}

namespace {
// PARITY: lua/sim/weapon.lua:802-821 SetEnabled(false) for the reload
bool Off(const Gun& g, const DefenceWeapon& w, int32_t f, int32_t extraSteps) {
	return w.releaseLead >= 0 && f < g.ready - extraSteps - w.releaseLead;
}
// PARITY: lua/sim/weapons/DefaultProjectileWeapon.lua:912-924 ResetTarget, once a shot; from then on until it is no longer off
bool LetsGo(const Gun& g, const DefenceWeapon& w, int32_t f, int32_t extraSteps) {
	return w.releaseAfter >= 0 && Off(g, w, f, extraSteps) && f >= g.ready - extraSteps - w.period + w.releaseAfter;
}
} // namespace

bool DefenceState::RosterOff(int32_t unit, int32_t f, int32_t extraSteps) const {
	bool any = false, all = true;
	EachRoster(*this, unit, [&](const Gun& g, const DefenceWeapon& w) { any = true; all = all && Off(g, w, f, extraSteps); });
	return any && all;
}

bool DefenceState::RosterLetsGo(int32_t unit, int32_t f, int32_t extraSteps) const {
	bool any = false, all = true;
	EachRoster(*this, unit, [&](const Gun& g, const DefenceWeapon& w) { any = true; all = all && LetsGo(g, w, f, extraSteps); });
	return any && all;
}

int32_t DefenceState::FireRoster(int32_t unit, int32_t f, int32_t period, std::vector<Gun>* flares) {
	int32_t fired = 0;
	EachRoster(*this, unit, [&](Gun& g, const DefenceWeapon& w) {
		if (f < g.ready) return;
		g.ready = f + period;
		if (flares != nullptr && w.flare && w.launches) flares->push_back(g);
		else ++fired;
	});
	return fired;
}

namespace {

namespace PR = Core::Projectiles;

float Length(const float (&v)[3]) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

void Clamp(float (&v)[3], float most) {
	const float len = Length(v);
	if (most <= 0 || len <= most) return;
	for (float& x : v) x *= most / len;
}

// PARITY:engine: a homing shot hits a projectile target when the target's place is within the target's own travel of one tick
// plus a slack of the segment the shot flew. from -> to: the flown step; v: the target's velocity a step
bool Hits(const float (&from)[3], const float (&to)[3], const float (&at)[3], const float (&v)[3], float sps) {
	PR::V3 a, b;
	PR::EntitySegment(PR::V3{from[0], from[1], from[2]}, PR::V3{to[0] - from[0], to[1] - from[1], to[2] - from[2]}, a, b);
	const PR::V3 d{b.x - a.x, b.y - a.y, b.z - a.z};
	float frac = 1;
	const float distSq = PR::SegmentPointDistSq(a, d, std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z), PR::V3{at[0], at[1], at[2]}, frac);
	const float travel = Length(v) * sps / HOMING_TICKS_PER_S;
	return distSq <= travel * travel + PR::HomingSlackSq(ELMOS_PER_MU);
}

// turn v toward the point by at most the angle of the given cosine and sine, at the given speed
void SteerAt(float (&v)[3], const float (&from)[3], const float (&to)[3], float turnCos, float turnSin, float speed) {
	float want[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
	const float wl = Length(want), vl = Length(v);
	if (wl <= 0) { if (vl > 0) for (float& x : v) x *= speed / vl; return; }
	for (float& x : want) x /= wl;
	if (vl <= 0) { for (int k = 0; k < 3; ++k) v[k] = want[k] * speed; return; }
	float dir[3] = {v[0] / vl, v[1] / vl, v[2] / vl};
	const float dot = std::clamp(dir[0] * want[0] + dir[1] * want[1] + dir[2] * want[2], -1.0f, 1.0f);
	if (dot >= turnCos) { for (int k = 0; k < 3; ++k) v[k] = want[k] * speed; return; }
	// the part of the wanted direction across the present one; straight behind: any level sideways turn
	float side[3] = {want[0] - dir[0] * dot, want[1] - dir[1] * dot, want[2] - dir[2] * dot};
	float sl = Length(side);
	if (sl < 1e-4f) {
		side[0] = -dir[2]; side[1] = 0; side[2] = dir[0];
		sl = Length(side);
		if (sl < 1e-4f) { side[0] = 1; side[2] = 0; sl = 1; }
	}
	const float s = turnSin / sl;
	for (int k = 0; k < 3; ++k) v[k] = (dir[k] * turnCos + side[k] * s) * speed;
}

// a charge does not steer: it slows to its cap, falls or rises, and stays under water once it is there
void Drift(Interceptor& c, const DefenceWeapon& w, const float (&p)[3], float (&v)[3]) {
	const bool under = p[1] < 0;
	if (under && !c.wet && w.waterSpeed > 0) {
		c.entered = true;
		v[0] = 0; v[1] = -w.waterSink; v[2] = 0;
	}
	c.wet = c.wet || under;
	if (c.age >= w.accelDelay) v[1] += w.accelY;
	Clamp(v, w.maxSpeed);
	if (c.entered) Clamp(v, w.waterSpeed);
	if (c.wet && p[1] + v[1] > -UNDER_SURFACE) v[1] = std::min(v[1], -UNDER_SURFACE - p[1]);
}

// a flare slows along its path and falls; it never flies backwards
void DriftFlare(const DefenceWeapon& w, float (&v)[3]) {
	const float len = Length(v);
	if (len > 0) for (float& x : v) x *= std::max(0.0f, len + w.accel) / len;
	v[1] += w.accelY;
	Clamp(v, w.maxSpeed);
}

// PARITY: some anti-torpedoes brake or sink once their target is gone
void DriftLost(const DefenceWeapon& w, float (&v)[3]) {
	const float len = Length(v);
	if (len > 0 && w.lostAccel < 0) for (float& x : v) x *= std::max(0.0f, len + w.lostAccel) / len;
	v[1] -= w.lostFall;
}

Missile* FindMissile(DefenceState& state, int32_t projectile) {
	if (projectile == NONE) return nullptr;
	const auto it = std::lower_bound(state.missiles.begin(), state.missiles.end(), projectile,
		[](const Missile& m, int32_t p) { return m.projectile < p; });
	return it != state.missiles.end() && it->projectile == projectile ? &*it : nullptr;
}

// each interceptor in flight: it hits its own target or steers on. Other missiles are passed through.
void StepInterceptors(DefenceState& state, int32_t f, float sps, DefenceWorld& world) {
	for (size_t i = 0; i < state.interceptors.size();) {
		Interceptor& c = state.interceptors[i];
		const DefenceWeapon& w = state.weapons[static_cast<size_t>(c.weaponDef)];
		float p[3], v[3];
		if (!world.Motion(c.projectile, p, v)) { ++i; continue; }
		Missile* m = FindMissile(state, c.target);
		float mp[3], mv[3];
		const bool seen = m != nullptr && world.Motion(m->projectile, mp, mv);
		if (seen) {
			bool hit = Hits(c.last, p, mp, mv, sps);
			if (!hit && m->lure == c.projectile) {   // the torpedo steers at this charge: its own flight can hit too
				const float was[3] = {mp[0] - mv[0], mp[1] - mv[1], mp[2] - mv[2]};
				hit = Hits(was, mp, p, v, sps);
			}
			if (hit) {   // both are struck: the interceptor is spent, the missile loses its damage
				const int32_t projectile = c.projectile, launcher = c.launcher, target = m->projectile;
				m->health -= w.damage;
				const bool dead = m->health <= 0;
				state.interceptors.erase(state.interceptors.begin() + static_cast<std::ptrdiff_t>(i));
				if (dead) state.MissileGone(target);
				world.Burst(projectile, target);
				if (dead) world.Kill(launcher, f, target);
				continue;
			}
		}
		if (c.target == NONE && !c.lost) {
			c.lost = true;
			if (w.tracks && w.lostFall <= 0) world.SetLife(c.projectile, std::max<int32_t>(1, static_cast<int32_t>(std::floor(LOST_LIFE_S * sps + 0.5f))));
		}
		const bool dry = !c.entered;
		if (w.flare) DriftFlare(w, v);
		else if (w.straight) {}   // PARITY: it was aimed where the missile would be, and does not steer
		else if (!w.tracks) Drift(c, w, p, v);
		else if (seen) SteerAt(v, p, mp, w.turnCos, w.turnSin, w.accel > 0 ? std::min(w.speed, Length(v) + w.accel) : w.speed);
		else if (c.lost) DriftLost(w, v);
		for (int k = 0; k < 3; ++k) c.last[k] = p[k];
		++c.age;
		if (dry && c.entered) world.SetVelocity(c.projectile, v);   // the water stops it at once
		else world.StepVelocity(c.projectile, v, c.wet ? -UNDER_SURFACE : PR::NO_CEILING);
		++i;
	}
}

// a redirect replaces the missile: the new one is the defence's, with the health the old one had left
void RedirectMissile(DefenceState& state, int32_t unit, int32_t ally, int32_t target, int32_t f, float sps, DefenceWorld& world) {
	const Missile* old = FindMissile(state, target);
	if (old == nullptr || old->redirected) return;   // PARITY: a missile is redirected once; the shot is spent
	const float health = old->health;
	const MissileKind kind = old->kind;
	const int32_t cap = old->cap;
	int32_t launcher = NONE;
	const int32_t made = world.Redirect(unit, target, launcher);
	if (made == NONE) return;
	state.MissileGone(target);
	state.MissileCreated(made, ally, health, kind);
	Missile* m = FindMissile(state, made);
	m->cap = cap;
	m->redirected = true;
	m->launcher = unit;
	m->returnTo = launcher;
	m->returnAt = f + std::max<int32_t>(1, static_cast<int32_t>(std::floor(REDIRECT_RETURN_S * sps + 0.5f)));
}

// a unit counts once on a missile, whichever of its guns shoot at it
bool Holds(const Defender& d, int32_t projectile, const Gun* but) {
	return std::any_of(d.guns.begin(), d.guns.end(), [&](const Gun& g) { return &g != but && g.target == projectile; });
}

void CountShooters(DefenceState& state) {
	for (Missile& m : state.missiles) m.shooters = 0;
	for (const Defender& d : state.defenders) {
		for (size_t i = 0; i < d.guns.size(); ++i) {
			const int32_t at = d.guns[i].target;
			if (at == NONE || std::any_of(d.guns.begin(), d.guns.begin() + static_cast<std::ptrdiff_t>(i), [at](const Gun& g) { return g.target == at; })) continue;
			if (Missile* m = FindMissile(state, at)) ++m->shooters;
		}
	}
}

} // namespace

void MeetPoint(const float (&from)[3], float speed, const float (&at)[3], const float (&v)[3], float (&out)[3]) {
	const float d[3] = {at[0] - from[0], at[1] - from[1], at[2] - from[2]};
	// |d + v t| = speed t
	const float a = v[0] * v[0] + v[1] * v[1] + v[2] * v[2] - speed * speed;
	const float b = 2 * (d[0] * v[0] + d[1] * v[1] + d[2] * v[2]);
	const float c = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
	float t = 0;
	if (std::abs(a) < 1e-6f) {
		if (b < 0) t = -c / b;
	} else if (const float under = b * b - 4 * a * c; under >= 0) {
		const float root = std::sqrt(under);
		const float t0 = (-b - root) / (2 * a), t1 = (-b + root) / (2 * a);
		const float lo = std::min(t0, t1), hi = std::max(t0, t1);
		t = lo > 0 ? lo : std::max(hi, 0.0f);
	}
	for (int k = 0; k < 3; ++k) out[k] = at[k] + v[k] * t;
}

void Step(DefenceState& state, int32_t f, const StepValues& values, DefenceWorld& world) {
	const float sps = static_cast<float>(std::max<int32_t>(1, values.stepsPerSecond));
	// interceptors first: they fly on when no missile is left
	StepInterceptors(state, f, sps, world);
	if (state.missiles.empty()) return;
	// a redirected missile whose delayed-kill step has arrived dies by the flare's launcher
	for (size_t i = 0; i < state.missiles.size();) {
		Missile& m = state.missiles[i];
		if (m.killAt == NONE || f < m.killAt) { ++i; continue; }
		const int32_t projectile = m.projectile;
		const int32_t launcher = m.launcher;
		state.missiles.erase(state.missiles.begin() + static_cast<std::ptrdiff_t>(i));
		world.Kill(launcher, f, projectile);
	}
	if (state.missiles.empty()) return;
	// a redirected one turns back at its launcher, or dies with none to go for
	for (size_t i = 0; i < state.missiles.size();) {
		Missile& m = state.missiles[i];
		if (m.returnAt == NONE || f < m.returnAt) { ++i; continue; }
		const int32_t projectile = m.projectile, launcher = m.launcher, back = m.returnTo;
		m.returnAt = NONE;
		m.returnTo = NONE;
		if (back != NONE) { world.ReturnTo(projectile, back); ++i; continue; }
		state.missiles.erase(state.missiles.begin() + static_cast<std::ptrdiff_t>(i));
		world.Kill(launcher, f, projectile);
	}
	if (state.missiles.empty()) return;
	// flares before guns: an enemy rocket inside the outer sphere is lured onto the flare (the flare counts to 3);
	// one touching the flare body dies at once, cap or not. Torpedoes are not lured.
	for (Flare& flare : state.flares) {
		if (flare.weaponDef < 0 || static_cast<size_t>(flare.weaponDef) >= state.isFlare.size() || !state.isFlare[flare.weaponDef]) continue;
		const float outer = state.flareWeapons[static_cast<size_t>(flare.weaponDef)].radii[2];
		float fp[3];
		if (!world.MissilePosition(flare.projectile, fp)) continue;
		for (size_t i = 0; i < state.missiles.size();) {
			Missile& m = state.missiles[i];
			if (m.kind != MissileKind::Rocket || world.SameSide(m.ally, flare.ally)) { ++i; continue; }
			float p[3];
			if (!world.MissilePosition(m.projectile, p)) { ++i; continue; }
			const float dx = p[0] - fp[0], dy = p[1] - fp[1], dz = p[2] - fp[2];
			const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
			if (dist <= FLARE_CONTACT_RADIUS) {
				const int32_t projectile = m.projectile;
				state.missiles.erase(state.missiles.begin() + static_cast<std::ptrdiff_t>(i));
				world.Kill(flare.launcher, f, projectile);
				continue;
			}
			if (dist <= outer && !m.redirected && flare.redirected < FLARE_MAX_REDIRECTED) {
				world.Lure(m.projectile, flare.projectile);
				m.redirected = true;
				m.launcher = flare.launcher;
				m.lure = flare.projectile;
				const float seconds = FLARE_KILL_BASE_S + FLARE_KILL_SPREAD_S * world.Random();
				m.killAt = f + static_cast<int32_t>(std::floor(seconds * sps + 0.5f));
				++flare.redirected;
			}
			if (m.lure == flare.projectile) world.LureAim(m.projectile, fp);   // its own flight steers it, not the engine's target
			++i;
		}
		if (state.missiles.empty()) return;
	}
	// a torpedo whose charge is gone goes back to its weapon's target; another charge may lure it again
	for (Missile& m : state.missiles) {
		if (m.lure != LURE_LOST) continue;
		m.lure = NONE;
		m.redirected = false;
		world.LureLost(m.projectile);
	}
	// charges after flares, before guns: an enemy torpedo inside the charge's sphere steers at the charge
	// (the charge counts to its deflect cap) for as long as the charge lives. The charge harms only the torpedo it was
	// launched at (StepInterceptors); any other passes through it.
	for (Charge& charge : state.charges) {
		if (charge.weaponDef < 0 || static_cast<size_t>(charge.weaponDef) >= state.isCharge.size() || !state.isCharge[charge.weaponDef]) continue;
		const ChargeWeapon& cw = state.chargeWeapons[static_cast<size_t>(charge.weaponDef)];
		float cp[3];
		if (!world.MissilePosition(charge.projectile, cp)) continue;
		for (Missile& m : state.missiles) {
			if (m.kind != MissileKind::Torpedo || world.SameSide(m.ally, charge.ally)) continue;
			float p[3];
			if (!world.MissilePosition(m.projectile, p)) continue;
			const float dx = p[0] - cp[0], dy = p[1] - cp[1], dz = p[2] - cp[2];
			const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
			if (dist <= cw.radius && !m.redirected && charge.deflected < cw.deflect) {
				world.LureTorpedo(m.projectile, charge.projectile);
				m.redirected = true;
				m.lure = charge.projectile;
				++charge.deflected;
			}
			if (m.lure == charge.projectile) world.LureAim(m.projectile, cp);
		}
	}
	// a gun that lets go does it here: within one step the others still find its place taken
	for (Defender& d : state.defenders)
		for (Gun& g : d.guns)
			if (LetsGo(g, state.weapons[g.weaponDef], f, values.extraSteps)) g.target = NONE;
	CountShooters(state);
	for (size_t di = 0; di < state.defenders.size(); ++di) {
		Defender& d = state.defenders[di];
		const int32_t u = d.unit;
		float up[3] = {0, 0, 0};
		const bool hasPos = world.UnitPosition(u, up);
		const int32_t ally = world.AllyTeam(u);
		for (Gun& g : d.guns) {
			const DefenceWeapon& w = state.weapons[g.weaponDef];
			// level distance to a missile of its kind and another side, in reach; below 0: none such
			const auto reach = [&](const Missile& m) {
				float p[3];
				if (m.kind != w.kind || world.SameSide(m.ally, ally) || !hasPos || !world.MissilePosition(m.projectile, p)) return -1.0f;
				const float dx = p[0] - up[0], dz = p[2] - up[2];
				const float dist = std::sqrt(dx * dx + dz * dz);
				return dist <= w.range && dist >= w.minRange ? dist : -1.0f;
			};
			if (g.target != NONE) {
				Missile* held = FindMissile(state, g.target);
				if (held == nullptr || reach(*held) < 0) {
					if (held != nullptr && !Holds(d, g.target, &g)) --held->shooters;
					g.target = NONE;
				}
			}
			if (world.Inactive(u)) continue;
			if (w.seabedOnly && (!hasPos || up[1] >= 0)) continue;   // PARITY: a walker's charges fire from the Seabed layer only
			// PARITY: no torpedo defence has Land among the layers it fires from (a walking destroyer drops no charges); no reload is spent
			if (w.kind == MissileKind::Torpedo && world.OnLand(u)) continue;
			// R1: the enemy missile nearest the defence, inside its range (ascending id: C-PRJ-1), that has a place free
			if (g.target == NONE) {
				if (Off(g, w, f, values.extraSteps)) continue;   // takes nothing
				if (!LooksAt(w, u, f) || (w.roster && world.Elsewhere(u))) continue;
				Missile* nearest = nullptr;
				float nearestD = 0;
				for (Missile& m : state.missiles) {
					if (m.shooters >= m.cap) continue;
					const float dist = reach(m);
					if (dist >= 0 && (nearest == nullptr || dist < nearestD)) { nearest = &m; nearestD = dist; }
				}
				if (nearest == nullptr) continue;
				if (!Holds(d, nearest->projectile, &g)) ++nearest->shooters;
				g.target = nearest->projectile;
			}
			if (f < g.ready) continue;
			const int32_t best = g.target;
			// PARITY: every muzzle of the firing launches at the weapon's one target; those left over once it is dead are spent
			const int32_t shots = std::max<int32_t>(1, w.shots);
			for (int32_t k = 0; k < shots; ++k) world.Shot(u, f, best);
			world.Fired(u, g.weapon, g.weaponDef, shots, best);
			if (w.launches) {   // real ones: they hit, or miss, on their own
				const Gun gun = g;
				for (int32_t k = 0; k < shots; ++k) {
					Interceptor i;
					i.projectile = world.Launch(u, gun.weapon, gun.weaponDef, k, best);
					if (i.projectile == NONE) continue;
					i.ally = ally;
					i.launcher = u;
					i.weaponDef = gun.weaponDef;
					i.target = w.flare ? NONE : best;
					i.lost = w.flare;   // it has no target to lose
					float v[3];
					if (world.Motion(i.projectile, i.last, v)) i.wet = i.last[1] < 0;
					state.InterceptorCreated(i);
				}
			}
			if (w.redirects) RedirectMissile(state, u, ally, best, f, sps, world);
			const bool instant = !w.launches && !w.redirects;
			auto it = std::find_if(state.missiles.begin(), state.missiles.end(),
				[best](const Missile& m) { return m.projectile == best; });
			for (int32_t k = 0; instant && k < shots && (k == 0 || it->health > 0); ++k) it->health = it->health - w.damage;
			if (instant && it->health <= 0) {   // 07-026 (CMB-015 v1 R4): dies only at 0 or below; no health (0) dies on the first hit
				state.missiles.erase(it);
				world.Kill(u, f, best);
			}
			const int32_t over = world.PeriodOverride(u);
			const int32_t period = over != NONE ? over : w.period;
			g.ready = f + period + values.extraSteps;
			if (state.missiles.empty()) return;
		}
	}
}

} // namespace KT1::Core::Defence
