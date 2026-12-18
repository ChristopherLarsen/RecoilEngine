/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Ballistics core: aiming and flight of gravity shells, matched to the community-patched original
// (docs/parity/ballistics.md in the game repo). Header only, no engine include. Units: distance in elmos, time in sim
// steps; g is the downward acceleration per step squared (positive). Random draws are passed in from the synced
// generator, so the order of draws is the caller's.

#ifndef KT1_CORE_BALLISTICS_BALLISTICS_H
#define KT1_CORE_BALLISTICS_BALLISTICS_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

namespace KT1::Core::Ballistics {

struct Vec { float x = 0, y = 0, z = 0; };

inline Vec Add(const Vec& a, const Vec& b) { return Vec{a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec Mul(const Vec& a, float k) { return Vec{a.x * k, a.y * k, a.z * k}; }
inline float Len2D(float dx, float dz) { return std::sqrt(dx * dx + dz * dz); }

// the engine's trig (streflop) in the sim; tests give the C library's
struct Trig {
	float (*sin)(float) = nullptr;
	float (*cos)(float) = nullptr;
	float (*atan)(float) = nullptr;
};

// The launch speed for a horizontal distance d: below the reduce distance the speed falls with the square root of
// d over that distance, so short shots fly a lower, slower arc (PARITY:BAL-MV).
inline float ReducedSpeed(float v, float d, float reduceDist) {
	if (reduceDist > d && reduceDist > 0 && d > 0) return v * std::sqrt(d / reduceDist);
	return v;
}

// The pitch (radians, up positive) that carries a shell of fixed speed v a horizontal distance d and a height dy.
// The speed is never solved for. high picks the steeper of the two roots, otherwise the flatter one (low arc and no
// arc preference both take it). Empty when no arc reaches (PARITY:BAL-ARC).
inline std::optional<float> SolveArc(const Trig& trig, float v, float g, float d, float dy, bool high) {
	if (!(v > 0)) return std::nullopt;
	if (!(g > 0) || !(d > 1e-4f)) return trig.atan(dy / std::max(d, 1e-4f));   // no gravity: straight at it
	const float k = d * d * g / (2 * v * v);
	const float disc = d * d - 4 * k * (dy + k);
	if (disc < 0) return std::nullopt;
	const float root = std::sqrt(disc);
	return trig.atan((high ? d + root : d - root) / (2 * k));
}

// The launch velocity for a pitch towards a ground direction (hx, hz unit).
inline Vec LaunchVelocity(const Trig& trig, float v, float pitch, float hx, float hz) {
	const float c = trig.cos(pitch);
	return Vec{hx * v * c, v * trig.sin(pitch), hz * v * c};
}

struct Aim {
	bool ok = false;
	Vec point;            // where the shell is aimed (led)
	float pitch = 0;      // radians
	float speed = 0;      // after the reduce-distance scaling
	float hx = 0, hz = 0;
	float steps = 0;      // the predicted flight time
};

// Lead for a gravity shell: the flight time is found again for each predicted target place, up to maxIter times, until it
// changes by no more than tolSteps (PARITY:BAL-LEAD: 10 rounds, 0.1 s). With no lead the target place is aimed at.
inline Aim AimShell(const Trig& trig, const Vec& muzzle, const Vec& target, const Vec& tvel, float v, float reduceDist,
		float g, bool high, bool lead, int32_t maxIter, float tolSteps) {
	Aim a;
	Vec p = target;
	float t = 0;
	const int32_t rounds = lead ? std::max(1, maxIter) : 1;
	for (int32_t i = 0; i < rounds; ++i) {
		const float dx = p.x - muzzle.x, dz = p.z - muzzle.z;
		const float d = Len2D(dx, dz);
		const float s = ReducedSpeed(v, d, reduceDist);
		const std::optional<float> pitch = SolveArc(trig, s, g, d, p.y - muzzle.y, high);
		if (!pitch) return a;   // out of reach: no aim
		const float vh = s * trig.cos(*pitch);
		const float tNew = vh > 1e-6f ? d / vh : 0;
		a.ok = true;
		a.point = p;
		a.pitch = *pitch;
		a.speed = s;
		a.hx = d > 1e-6f ? dx / d : 0;
		a.hz = d > 1e-6f ? dz / d : 1;
		a.steps = tNew;
		if (!lead || (i > 0 && std::fabs(tNew - t) <= tolSteps)) break;
		t = tNew;
		p = Vec{target.x + tvel.x * t, target.y, target.z + tvel.z * t};
	}
	return a;
}

// Gaussian draws by the polar method, the second value of each pair kept for the next call (the original's generator
// does the same, so the order of draws follows it). uniform() gives [0, 1).
struct Gauss {
	bool held = false;
	float keep = 0;
	template<class U> float Next(U&& uniform) {
		if (held) { held = false; return keep; }
		float u, w, s;
		do {
			u = 2 * uniform() - 1;
			w = 2 * uniform() - 1;
			s = u * u + w * w;
		} while (s >= 1 || s == 0);
		const float m = std::sqrt(-2 * std::log(s) / s);
		keep = w * m;
		held = true;
		return u * m;
	}
};

// FiringRandomness: a normal jitter of the pitch and then the heading, each N(0,1) times the randomness in degrees
// (PARITY:BAL-FR). Returns the jittered pitch and heading in radians.
struct Jitter { float pitch = 0, heading = 0; };
template<class U> Jitter FiringJitter(Gauss& g, U&& uniform, float pitch, float heading, float randomnessDeg) {
	if (!(randomnessDeg > 0)) return Jitter{pitch, heading};
	constexpr float DEG = 3.14159265f / 180;   // DESIGN: degrees to radians
	const float dp = g.Next(uniform) * randomnessDeg * DEG;
	const float dh = g.Next(uniform) * randomnessDeg * DEG;
	return Jitter{pitch + dp, heading + dh};
}

// MuzzleVelocityRandom: the speed with a normal draw times the random part, before the reduce-distance scaling
// (PARITY:BAL-MV).
template<class U> float RandomSpeed(Gauss& g, U&& uniform, float v, float random) {
	return random > 0 ? v + g.Next(uniform) * random : v;
}

// One sim step: gravity and acceleration added to the velocity, the position moved by the mean of the old and the new
// velocity (PARITY:BAL-STEP).
inline void Step(Vec& pos, Vec& vel, float g, const Vec& accel = Vec{}) {
	const Vec nv{vel.x + accel.x, vel.y - g + accel.y, vel.z + accel.z};
	pos = Add(pos, Mul(Add(vel, nv), 0.5f));
	vel = nv;
}

// The first point of the segment a..b at or below the ground (or the water plane, when water is above it), found by
// sampling the segment and halving the last gap (PARITY:BAL-HIT). Empty when the whole segment stays above.
template<class H> std::optional<Vec> SweepGround(const Vec& a, const Vec& b, H&& height, float water = -1e30f,
		int32_t samples = 8, int32_t halves = 12) {
	auto below = [&](const Vec& p) { return p.y <= std::max(height(p.x, p.z), water); };
	auto at = [&](float t) { return Vec{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t}; };
	if (below(a)) return a;
	float lo = 0;
	for (int32_t i = 1; i <= samples; ++i) {
		const float hi = static_cast<float>(i) / static_cast<float>(samples);
		if (!below(at(hi))) { lo = hi; continue; }
		float l = lo, h = hi;
		for (int32_t k = 0; k < halves; ++k) {
			const float m = (l + h) / 2;
			if (below(at(m))) h = m; else l = m;
		}
		return at(h);
	}
	return std::nullopt;
}

struct Path {
	std::vector<Vec> points;   // the position after each step, the launch first
	bool hit = false;
	Vec impact;
	int32_t steps = 0;
};

// A shell flown from pos with vel until the ground stops it or maxSteps pass.
template<class H> Path Fly(Vec pos, Vec vel, float g, H&& height, int32_t maxSteps, float water = -1e30f) {
	Path p;
	p.points.push_back(pos);
	for (int32_t s = 1; s <= maxSteps; ++s) {
		const Vec from = pos;
		Step(pos, vel, g);
		p.steps = s;
		if (const std::optional<Vec> h = SweepGround(from, pos, height, water)) {
			p.hit = true;
			p.impact = *h;
			p.points.push_back(*h);
			return p;
		}
		p.points.push_back(pos);
	}
	return p;
}

// ---- turret: tolerance, limits, slew (PARITY:BAL-TOL) ----------------------------------------------------------------

constexpr float PI = 3.14159265f;   // DESIGN: the constant

// the signed smallest angle from a to b, radians
inline float AngleDiff(float a, float b) {
	float d = b - a;   // wrapped by whole turns, no fmod: the same on every machine (sync)
	if (!(d == d) || std::fabs(d) > 1e6f) return 0;
	while (d > PI) d -= 2 * PI;
	while (d < -PI) d += 2 * PI;
	return d;
}

// Each axis is checked on its own: yaw and pitch must each be within the tolerance (degrees). A weapon that fires on yaw
// alone skips the pitch check.
inline bool OnTarget(float yaw, float pitch, float wantYaw, float wantPitch, float toleranceDeg, bool yawOnly) {
	const float tol = toleranceDeg * PI / 180;
	if (std::fabs(AngleDiff(yaw, wantYaw)) > tol) return false;
	return yawOnly || std::fabs(AngleDiff(pitch, wantPitch)) <= tol;
}

// The wanted angle held within centre plus or minus half the range; a half range of half a turn or more is no limit.
inline float ClampAxis(float want, float centre, float halfRange) {
	if (halfRange >= PI - 1e-4f) return want;
	const float d = AngleDiff(centre, want);
	return centre + std::clamp(d, -halfRange, halfRange);
}

// One step of turning towards the wanted angle at most maxStep radians (the turret speed per second over the steps in a
// second: the original's tick is a tenth of a second).
inline float Slew(float cur, float want, float maxStep) {
	const float d = AngleDiff(cur, want);
	return cur + std::clamp(d, -maxStep, maxStep);
}

// ---- launch direction (PARITY:BAL-BARREL) ---------------------------------------------------------------------------

// The shell leaves along the barrel as it points now, not along the solved aim, unless the weapon asks for the solution
// (or drops straight down). Within the firing tolerance the two differ by at most the tolerance on each axis.
struct Dir { float pitch = 0, heading = 0; };
inline Dir LaunchDir(const Dir& barrel, const Dir& solution, bool useSolution) {
	return useSolution ? solution : barrel;
}
inline Vec DirVelocity(const Trig& trig, float v, const Dir& d) {
	return LaunchVelocity(trig, v, d.pitch, trig.sin(d.heading), trig.cos(d.heading));   // heading 0 = +z
}

// ---- entities (PARITY:BAL-HIT) --------------------------------------------------------------------------------------

// The share (0..1) of the step a..b where it first meets a sphere, or empty. The segment is lengthened by a hundredth at
// each end; a step shorter than 0.01 is tested as a sphere of radius 1 round its end.
inline std::optional<float> SweepSphere(const Vec& a, const Vec& b, const Vec& c, float r) {
	const Vec d{b.x - a.x, b.y - a.y, b.z - a.z};
	const float len2 = d.x * d.x + d.y * d.y + d.z * d.z;
	if (len2 < 1e-4f) {
		const float ex = b.x - c.x, ey = b.y - c.y, ez = b.z - c.z;
		const float rr = r + 1;
		if (ex * ex + ey * ey + ez * ez <= rr * rr) return 1.0f;
		return std::nullopt;
	}
	const Vec s{a.x - d.x * 0.01f, a.y - d.y * 0.01f, a.z - d.z * 0.01f};
	const float k = 1.02f;   // the lengthened segment s + d*k*t, t in 0..1
	const Vec e{d.x * k, d.y * k, d.z * k};
	const Vec m{s.x - c.x, s.y - c.y, s.z - c.z};
	const float A = e.x * e.x + e.y * e.y + e.z * e.z;
	const float B = 2 * (m.x * e.x + m.y * e.y + m.z * e.z);
	const float C = m.x * m.x + m.y * m.y + m.z * m.z - r * r;
	if (C <= 0) return 0.0f;
	const float disc = B * B - 4 * A * C;
	if (disc < 0) return std::nullopt;
	const float t = (-B - std::sqrt(disc)) / (2 * A);
	if (t < 0 || t > 1) return std::nullopt;
	return std::clamp((t * k - 0.01f), 0.0f, 1.0f);   // back to a share of a..b
}

// Against a projectile target the hit is the distance squared within the target's step squared plus a half.
inline bool HitsProjectile(const Vec& shot, const Vec& target, const Vec& targetVel) {
	const float dx = shot.x - target.x, dy = shot.y - target.y, dz = shot.z - target.z;
	const float v2 = targetVel.x * targetVel.x + targetVel.y * targetVel.y + targetVel.z * targetVel.z;
	return dx * dx + dy * dy + dz * dz <= v2 + 0.5f;
}

// ---- bombs (PARITY:BAL-BOMB) ----------------------------------------------------------------------------------------

// Release on an attack run at a quarter of the top air speed or more, once the target is within the drop threshold
// (horizontal). Between one and two thresholds out, release only when the plane is heading at the target within 30
// degrees (the cosine 0.866).
inline bool BombRelease(bool attackRun, float speed, float maxAirSpeed, const Vec& plane, const Vec& planeVel,
		const Vec& target, float threshold) {
	if (!attackRun || speed < 0.25f * maxAirSpeed) return false;
	const float dx = target.x - plane.x, dz = target.z - plane.z;
	const float d = Len2D(dx, dz);
	if (d < threshold) return true;
	if (d >= 2 * threshold) return false;
	const float hv = Len2D(planeVel.x, planeVel.z);
	if (!(hv > 0) || !(d > 0)) return false;
	return (dx * planeVel.x + dz * planeVel.z) / (d * hv) >= 0.866f;
}

// A realistic bomb starts with the plane's velocity, turned in the horizontal towards the target with its speed kept.
inline Vec BombVelocity(const Vec& planeVel, const Vec& plane, const Vec& target) {
	const float hv = Len2D(planeVel.x, planeVel.z);
	const float dx = target.x - plane.x, dz = target.z - plane.z, d = Len2D(dx, dz);
	if (!(hv > 0) || !(d > 0)) return planeVel;
	return Vec{dx / d * hv, planeVel.y, dz / d * hv};
}

// ---- tracking projectiles (PARITY:BAL-TRACK) ------------------------------------------------------------------------

// The time (steps) for a shot of top speed s from m to meet a target at p moving at tv, from |p + tv t - m| = s t; the
// smaller positive root. Empty when it can never catch it.
inline std::optional<float> InterceptTime(const Vec& m, const Vec& p, const Vec& tv, float s) {
	const Vec r{p.x - m.x, p.y - m.y, p.z - m.z};
	const float a = tv.x * tv.x + tv.y * tv.y + tv.z * tv.z - s * s;
	const float b = 2 * (r.x * tv.x + r.y * tv.y + r.z * tv.z);
	const float c = r.x * r.x + r.y * r.y + r.z * r.z;
	if (std::fabs(a) < 1e-9f) {
		if (std::fabs(b) < 1e-9f) return std::nullopt;
		const float t = -c / b;
		return t >= 0 ? std::optional<float>(t) : std::nullopt;
	}
	const float disc = b * b - 4 * a * c;
	if (disc < 0) return std::nullopt;
	const float q = std::sqrt(disc);
	float t1 = (-b - q) / (2 * a), t2 = (-b + q) / (2 * a);
	if (t1 > t2) std::swap(t1, t2);
	if (t1 >= 0) return t1;
	if (t2 >= 0) return t2;
	return std::nullopt;
}

// The aim point a tracking shot steers at when it leads its target: the time is the distance over the top speed (per
// step), first from the shot to the target's aim point, then again from the shot to that first guess; both guesses
// project from the target's aim point along its velocity (per step).
inline Vec LeadPoint(const Vec& pos, const Vec& aim, const Vec& tv, float maxSpeed) {
	if (!(maxSpeed > 0)) return aim;
	const auto dist = [](const Vec& a, const Vec& b) {
		const float x = b.x - a.x, y = b.y - a.y, z = b.z - a.z;
		return std::sqrt(x * x + y * y + z * z);
	};
	const float t1 = dist(pos, aim) / maxSpeed;
	const Vec p1 = Add(aim, Mul(tv, t1));
	const float t2 = dist(pos, p1) / maxSpeed;
	return Add(aim, Mul(tv, t2));
}

// One step of a tracking shot (no gravity), in the original's order: the nose (fwd, unit) turns towards the aim by at
// most turn radians; the velocity gains fwd times accel; with velocityAlign the velocity is projected onto the nose
// (the sideways part is lost, not turned); the speed is capped at maxSpeed when it is above zero; the shot moves by the
// new velocity. turn is the turn rate in degrees a second times pi/180 over the steps in a second.
inline void TrackStep(const Trig& trig, Vec& pos, Vec& vel, Vec& fwd, const Vec& aim, float turn, float accel,
		float maxSpeed, bool velocityAlign) {
	const Vec want{aim.x - pos.x, aim.y - pos.y, aim.z - pos.z};
	const float wl = std::sqrt(want.x * want.x + want.y * want.y + want.z * want.z);
	if (wl > 0) {
		const Vec w{want.x / wl, want.y / wl, want.z / wl};
		const float cosA = std::clamp(fwd.x * w.x + fwd.y * w.y + fwd.z * w.z, -1.0f, 1.0f);
		const float c = trig.cos(turn);
		if (cosA >= c) {
			fwd = w;   // within one step's turn: face the aim
		} else {       // turn the nose towards w by turn, in their plane
			const Vec perp{w.x - fwd.x * cosA, w.y - fwd.y * cosA, w.z - fwd.z * cosA};
			const float pl = std::sqrt(perp.x * perp.x + perp.y * perp.y + perp.z * perp.z);
			if (pl > 1e-9f) {
				const float s = trig.sin(turn);
				fwd = Vec{fwd.x * c + perp.x / pl * s, fwd.y * c + perp.y / pl * s, fwd.z * c + perp.z / pl * s};
			}
		}
	}
	vel = Add(vel, Mul(fwd, accel));
	if (velocityAlign) vel = Mul(fwd, vel.x * fwd.x + vel.y * fwd.y + vel.z * fwd.z);
	const float sp = std::sqrt(vel.x * vel.x + vel.y * vel.y + vel.z * vel.z);
	if (maxSpeed > 0 && sp > maxSpeed) vel = Mul(vel, maxSpeed / sp);
	pos = Add(pos, vel);
}

} // namespace KT1::Core::Ballistics

#endif // KT1_CORE_BALLISTICS_BALLISTICS_H
