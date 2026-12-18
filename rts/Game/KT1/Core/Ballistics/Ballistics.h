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

} // namespace KT1::Core::Ballistics

#endif // KT1_CORE_BALLISTICS_BALLISTICS_H
