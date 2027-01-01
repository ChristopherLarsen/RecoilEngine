/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: MissilePath.h.
#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Core/Silo/MissilePath.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace KT1::Core::Silo {

namespace {

constexpr float PI = 3.14159265f, RAD = PI / 180.0f;   // DESIGN: a half turn in radians
constexpr float HALF = 0.5f;          // PARITY:faf-re projectile/Projectile.cpp:900-903: a step moves by the mean of its two velocities
constexpr float LEAST = 1e-4f;        // DESIGN: no division by 0
constexpr float LEAST_WAY = 0.5f;     // DESIGN: map units; a target on the launcher itself would never be reached
constexpr float STEPS_A_S = 10.0f;    // PARITY:faf-re: 1 / PATH_STEP_S

// PARITY:faf TacticalMissileComponent.lua MovementThread, semiballisticcomponent.lua
constexpr float END_SHARE = 0.25f;               // PARITY:faf: the last part of the glide, where no distance is given
constexpr float END_TURN_PER_WEAVE = 0.6f;       // PARITY:faf: it then turns 1 + this x weave times as fast
constexpr float WEAVE_FROM = 1.0f;               // PARITY:faf: a missile that weaves more than this does not hold the arc
constexpr float AT_TOP = 0.95f;                  // PARITY:faf: from this share of its top speed it counts as at the top
constexpr float SLOW_STEP_S = 0.2f;              // PARITY:faf: it slows down in steps of this length
constexpr int32_t SLOW_WAIT = 3;   // PARITY:faf
constexpr float LATE_TURN[] = {40, 30, 20, 10};  // PARITY:faf degrees a second, once it should have hit; KT1 lint: allow frame-literal degrees
constexpr int32_t LATE_WAIT = 6;   // PARITY:faf
struct Ramp { float over; int32_t steps, wait; float turn; };
constexpr Ramp RAMPS[] = {{4, 10, 4, 5}, {2, 5, 4, 10}, {1, 5, 2, 10}};   // PARITY:faf glide left (s), steps, wait, degrees a second more each
constexpr float RAMP_NONE = 50;   // PARITY:faf

// PARITY:faf NukeProjectile.lua MovementThread, SetTurnRateByDist
constexpr int32_t NUKE_CLIMB = 26, NUKE_CLIMBS = 3, NUKE_TURN = 21;   // PARITY:faf
constexpr float NUKE_TURN_RATE = 45, NUKE_DIVE_RATE = 50, NUKE_CRUISE_ACCEL = 0.001f;   // PARITY:faf
constexpr float NUKE_FAR = 150, NUKE_MID = 75, NUKE_NEAR = 32;   // PARITY:faf: map units on the ground to the target
constexpr int32_t NUKE_WAIT = 6, NUKE_WAIT_MID = 4, NUKE_WAIT_NEAR = 2;   // PARITY:faf

// one missile in its plane: h along the ground, y up from the launcher, map units
class Flyer {
public:
	Flyer(const FlightDef& def, const Trig& t, float far, float high)
		: trig(t), D(far), H(high), v(def.start), accel(*def.accel), cap(*def.top), angle(def.angle * RAD) { Keep(); }

	// the original's WaitTicks(n) lasts n - 1 steps, one at least; false: it has arrived
	bool Wait(int32_t n) {
		for (int32_t k = std::max(1, n - 1); k > 0 && !done; --k) Step();
		return !done;
	}
	bool WaitS(float seconds) { return Wait(static_cast<int32_t>(seconds * STEPS_A_S)); }
	float Away() const { return Len(D - h, H - y); }
	static float Len(float a, float b) { return std::sqrt(a * a + b * b); }

	const Trig& trig;
	const float D, H;
	float h = 0, y = 0, v, accel, cap, angle, turn = 0;   // turn: degrees a second
	bool guided = false, done = false;
	std::vector<float> along, height;

private:
	void Keep() {
		along.push_back(h);
		height.push_back(y);
	}
	// PARITY:faf-re Projectile::UpdateTracking and the motion step: turn the nose, keep the speed along it, push, cap, move by the mean
	void Step() {
		const float vh = v * trig.cosine(angle), vy = v * trig.sine(angle);
		if (guided) {
			float off = trig.atan2(H - y, D - h) - angle;
			off -= 2 * PI * std::floor((off + PI) / (2 * PI));   // DESIGN: into half a turn either way
			const float most = turn * RAD * PATH_STEP_S;
			off = std::clamp(off, -most, most);
			angle += off;
			v *= std::max(0.0f, trig.cosine(off));
		}
		v = std::min(cap, v + accel * PATH_STEP_S);
		const float nh = v * trig.cosine(angle), ny = v * trig.sine(angle);
		h += (vh + nh) * HALF * PATH_STEP_S;
		y += (vy + ny) * HALF * PATH_STEP_S;
		Keep();
		done = static_cast<int32_t>(along.size()) > PATH_STEPS_MOST
			|| (guided && (Away() <= v * PATH_STEP_S || (y <= H && ny < 0)));
	}
};

void FlyStrategic(Flyer& f) {
	for (int32_t k = 0; k < NUKE_CLIMBS; ++k) f.Wait(NUKE_CLIMB);   // straight up
	f.guided = true;
	f.turn = NUKE_TURN_RATE;
	f.Wait(NUKE_TURN);
	f.turn = 0;                          // level: it keeps the speed it has now
	f.accel = NUKE_CRUISE_ACCEL;
	int32_t wait = NUKE_WAIT;
	while (!f.done) {
		const float left = std::fabs(f.D - f.h);
		if (left > NUKE_FAR) f.turn = 0;
		else if (left > NUKE_MID) wait = NUKE_WAIT_MID;
		else if (left > NUKE_NEAR) wait = NUKE_WAIT_NEAR;
		else f.turn = NUKE_DIVE_RATE;
		f.Wait(wait);
	}
}

// the glide's even turn (degrees a second) and its length in seconds: a circle's arc from the heading now to the target
float Glide(const Flyer& f, float& seconds) {
	const float away = std::max(LEAST, f.Away()), a = f.D - f.h, b = f.H - f.y;
	const float nh = f.trig.cosine(f.angle), ny = f.trig.sine(f.angle);
	const float along = (a * nh + b * ny) / away, side = std::fabs(a * ny - b * nh) / away;
	const float off = f.trig.atan2(side, along);
	const float arc = side > LEAST ? off * away / side : away;
	float mean = f.cap;
	if (f.v < f.cap * AT_TOP) {
		const float run = (f.cap * f.cap - f.v * f.v) / (2 * f.accel);   // DESIGN: kinematics
		mean = arc < run ? (f.v + std::sqrt(2 * f.accel * arc + f.v * f.v)) / 2   // DESIGN: kinematics
			: ((f.cap + f.v) / 2 * run + f.cap * (arc - run)) / arc;   // DESIGN: kinematics
	}
	seconds = arc / std::max(LEAST, mean);
	return 2 * off / RAD / std::max(LEAST, seconds);   // PARITY:faf TurnRateFromDistance
}

// the glide of `seconds` up to its last part of `end` seconds, slowed to the end speed by then; false: it has arrived
bool FlyGlide(Flyer& f, const FlightDef& d, float seconds, float end) {
	if (!d.endSpeed) return f.WaitS(seconds - end);
	const float top = f.cap;
	const float slow = std::fabs(top - *d.endSpeed) / f.accel;
	const float run = std::fabs(*d.endSpeed * *d.endSpeed - top * top) / (2 * f.accel);   // DESIGN: kinematics
	const float before = seconds - end * *d.endSpeed / top - run / top;
	if (before > 0 && !f.WaitS(before)) return false;
	const int32_t steps = static_cast<int32_t>(slow / SLOW_STEP_S + LEAST);
	for (int32_t k = 1; k <= steps; ++k) {
		f.cap = top - (top - *d.endSpeed) * static_cast<float>(k) * SLOW_STEP_S / slow;
		if (!f.Wait(SLOW_WAIT)) return false;
	}
	f.cap = *d.endSpeed;
	return true;
}

void FlyTactical(Flyer& f, const FlightDef& d, float weave) {
	f.guided = true;
	f.turn = d.launchTurn;
	if (!f.Wait(static_cast<int32_t>(d.launchTicks))) return;
	// the climb: an even turn to the boost angle by the time it is up at the arc's height
	const float boost = d.boostAngle * RAD, by = boost - f.angle;
	const float rise = std::max(d.minHeight, f.H + std::fabs(f.D - f.h) / d.heightFactor - f.y);
	const float up = f.cap * (std::fabs(by) > LEAST ? (f.trig.cosine(f.angle) - f.trig.cosine(boost)) / by : f.trig.sine(boost));
	const float climb = up > LEAST ? rise / up : 0;
	f.turn = climb > 0 ? std::fabs(by) / RAD / climb : 0;
	if (!f.Wait(static_cast<int32_t>(climb * STEPS_A_S + 1))) return;
	float seconds = 0;
	const float glide = Glide(f, seconds);
	if (weave > WEAVE_FROM) {
		const Ramp* r = std::find_if(std::begin(RAMPS), std::end(RAMPS), [seconds](const Ramp& x) { return seconds > x.over; });
		if (r == std::end(RAMPS)) f.turn = RAMP_NONE;
		else {
			for (int32_t k = 1; k <= r->steps; ++k) {
				if (!f.Wait(r->wait)) return;
				f.turn = r->turn * static_cast<float>(k);
			}
			seconds -= r->over;
		}
	} else f.turn = glide;
	const float end = d.endDistance ? *d.endDistance / std::max(LEAST, d.endSpeed.value_or(f.cap)) : seconds * END_SHARE;
	if (!FlyGlide(f, d, seconds, end)) return;
	f.turn = (1 + END_TURN_PER_WEAVE * weave) * glide;
	if (!f.WaitS(end + 1)) return;
	for (const float turn : LATE_TURN) {
		f.turn = turn;
		if (!f.Wait(LATE_WAIT)) return;
	}
	while (!f.done) f.Wait(LATE_WAIT);
}

// PARITY:faf TacticalMissileComponent.lua, SemiBallisticComponent.lua: a missile draws its own launch and climb, each once, evenly to either side
FlightDef Drawn(FlightDef d, RandomFn random) {
	if (random == nullptr) return d;
	const auto spread = [random](float& value, float range) { if (range > 0) value += range * (2 * random() - 1); };
	spread(d.launchTurn, d.launchTurnRange);
	if (d.launchTicksRange > 0) {   // whole steps, both ends included
		const float most = 2 * d.launchTicksRange;
		d.launchTicks = std::max(0.0f, d.launchTicks - d.launchTicksRange + std::min(most, std::floor(random() * (most + 1))));
	}
	spread(d.boostAngle, d.boostAngleRange);
	spread(d.heightFactor, d.heightFactorRange);
	spread(d.minHeight, d.minHeightRange);
	return d;
}

float Sample(const std::vector<float>& v, const Missile& m, int32_t f, float fps) {
	const float at = std::max(0.0f, static_cast<float>(f - m.launchFrame) / fps / PATH_STEP_S);
	const size_t i = static_cast<size_t>(at);
	if (f >= m.hitFrame || i + 1 >= v.size()) return v.back();
	return v[i] + (v[i + 1] - v[i]) * (at - static_cast<float>(i));
}

} // namespace

bool Route(Missile& m, const Def& d, const Trig& trig, float fps, float mu, RandomFn random) {
	const FlightDef w = Drawn(d.flight, random);
	if (!w.Set() || !(fps > 0) || !(mu > 0) || trig.sine == nullptr || trig.cosine == nullptr || trig.atan2 == nullptr) return false;
	m.dist = Dist(m.sx, m.sz, m.x, m.z) / mu;
	const float high = (std::max(0.0f, m.y) - m.sy) / mu;   // it bursts on the ground, or on the water over it (the surface is at 0)
	Flyer f(w, trig, std::max(LEAST_WAY, m.dist), high);
	if (m.kind == static_cast<int32_t>(Kind::Strategic)) FlyStrategic(f);
	else FlyTactical(f, w, d.zigMu.value_or(0.0f));
	m.way = std::move(f.along);
	m.up = std::move(f.height);
	for (float& s : m.way) s = m.dist > LEAST ? s / m.dist : 0;
	for (float& s : m.up) s = m.sy + s * mu;
	m.way.back() = 1;   // the last step ends on the target
	m.up.back() = m.sy + high * mu;
	m.hitFrame = m.launchFrame + Frames(static_cast<float>(m.way.size() - 1) * PATH_STEP_S, fps);
	return true;
}

void Leave(Missile& m, float x, float y, float z, float mu) {
	m.waits = false;
	for (size_t i = 0; i < m.up.size() && i < m.way.size(); ++i) m.up[i] += (y - m.sy) * (1.0f - m.way[i]);   // the end stays at the target
	m.sx = x;
	m.sy = y;
	m.sz = z;
	if (mu > 0) m.dist = Dist(m.sx, m.sz, m.x, m.z) / mu;
}

void Straight(Missile& m, float from, float fps) {
	const int32_t n = std::max(1, static_cast<int32_t>(std::ceil(static_cast<float>(m.hitFrame - m.launchFrame) / fps / PATH_STEP_S)));
	const float to = std::max(0.0f, m.y);
	const float span = std::max(LEAST, static_cast<float>(m.hitFrame - m.launchFrame) / fps / PATH_STEP_S);
	m.way.clear();
	m.up.clear();
	for (int32_t k = 0; k <= n; ++k) {
		const float s = k == n ? 1.0f : static_cast<float>(k) / span;
		m.way.push_back(s);
		m.up.push_back(from + (to - from) * s);
	}
}

float WayAt(const Missile& m, int32_t f, float fps) {
	if (!m.way.empty() && fps > 0) return Sample(m.way, m, f, fps);
	const float span = static_cast<float>(std::max(1, m.hitFrame - m.launchFrame));
	return std::max(0.0f, std::min(1.0f, static_cast<float>(f - m.launchFrame) / span));
}

std::optional<float> HeightAt(const Missile& m, int32_t f, float fps) {
	if (m.up.empty() || !(fps > 0)) return std::nullopt;
	return Sample(m.up, m, f, fps);
}

} // namespace KT1::Core::Silo
