/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// T2-LAND-SUICIDE-X. The authored Burster R2/R3 linkage and contact paths, in S3O space.
// +Y up, +Z forward, +X left. DESIGN: dimensions in elmos, rotations in radians.
#ifndef KT1_CORE_UNITSCRIPT_BURSTER_H
#define KT1_CORE_UNITSCRIPT_BURSTER_H

#include <algorithm>
#include <cmath>
#include <string>

namespace KT1::Core::UnitScript::Burster {

struct Rig {
	struct Jack { int sleeve, ram, stage, sole; };
	Jack jacks[2] = {};
	bool active = false;
};

template<class Find>
Rig Bind(Find find) {
	Rig rig;
	for (int i = 0; i < 2; ++i) {
		const auto n = std::to_string(i + 1);
		auto& j = rig.jacks[i];
		j = {find("sleeve" + n), find("ram" + n), find("stage" + n), find("sole" + n)};
		if (j.sleeve < 0 || j.ram < 0 || j.stage < 0 || j.sole < 0) return {};
	}
	rig.active = true;
	return rig;
}

constexpr float STRIDE = 5.978666667f;   // DESIGN: 3 cycles per 17.936 elmos, independent of changes in speed
constexpr float PIVOT = 0.523598776f;    // DESIGN: 30 degrees per turn cycle
constexpr float PI = 3.141592654f;

// Synced UnitScript supplies the engine's deterministic trig. The engine-free
// tests use their local math library and compare against authored contacts.
struct Trig {
	float (*sin)(float);
	float (*cos)(float);
	float (*asin)(float);
	float (*acos)(float);
	float (*atan2)(float, float);
};

struct Motion {
	float rate, travel, yaw;
};

// Both feet share one clock. In a bend, shorten the step so neither the forward
// travel nor the yaw exceeds the authored stroke. Reversing mirrors the travel.
inline Motion Drive(float speed, float turn) {
	const float rate = std::max(std::fabs(speed) / STRIDE, std::fabs(turn) / PIVOT);
	if (rate == 0) return {};
	return {rate, speed / rate, turn / rate};
}

struct Angles { float x, y, z; };
struct Leg {
	Angles hip, ankle;
	float knee, sleeve, ram, stageY, stageZ;
};
struct Pose {
	float x, y;
	Leg legs[2];
};

struct Point { float x, z; };

// Express the fixed contact at mid-stance in the moving chassis frame.
// The centre follows a circular arc when advancing and pivoting together.
inline Point Anchor(const Trig& trig, Motion m, float side, float delta) {
	const float x = side * 1.571f, z = -1.193f;
	const float a = delta * m.yaw;
	if (std::fabs(a) < 0.00001f) return {x, z + delta * m.travel};
	const float c = trig.cos(a), s = trig.sin(a);
	const float dz = delta * m.travel * (s / a);
	return {x*c + z*s + dz*s/(1+c), z*c - x*s + dz};
}

inline Leg Solve(const Trig& trig, Motion m, float side, float phase, float sway, float bob) {
	// The foot is planted for half a cycle. Match contact velocity and
	// acceleration at both ends of the return stroke.
	const float u = std::max(0.0f, 2*phase - 1);
	const float mix = u*u*u * (10 + u*(-15 + 6*u));
	const float delta = 0.25f - phase;
	const auto a = Anchor(trig, m, side, delta);
	const auto b = Anchor(trig, m, side, delta + 1);
	const float wave = trig.sin(PI*u);
	const float lift = (0.225f + 0.117f * std::fabs(m.travel)/STRIDE) * wave*wave;
	const float heading = (delta + mix) * m.yaw;
	const float dx = a.x + mix*(b.x - a.x) - side*1.571f - sway;
	const float aft = -(a.z + mix*(b.z - a.z)) - 0.580f;
	const float down = 2.252f + bob - (0.51204f + lift);   // DESIGN: ankle height plus sole clearance
	const float drop = std::sqrt(dx*dx + down*down);
	const float dist = std::sqrt(drop*drop + aft*aft);
	constexpr float thigh = 2.22472021f, shin = 2.81044000f;
	const float cosine = (dist*dist + thigh*thigh - shin*shin) / (2*dist*thigh);
	const float upper = trig.atan2(-drop, aft) + trig.acos(std::clamp(cosine, -1.0f, 1.0f));
	const float cu = trig.cos(upper), su = trig.sin(upper);
	const float lower = trig.atan2(thigh*su + drop, thigh*cu - aft);
	const float cl = trig.cos(lower), sl = trig.sin(lower);
	const float hip = upper - 0.283362594f, calf = lower - 0.998090596f;

	// Recoil composes Y-X-Z. Hip = Rz(-roll) Rx(hip), foot =
	// Rx(-calf) Rz(roll) Ry(heading), so the sole stays level and planted.
	const float sr = -dx/drop, cr = down/drop, sh = trig.sin(hip), ch = trig.cos(hip);
	const float sc = trig.sin(calf), cc = trig.cos(calf), sy = trig.sin(heading), cy = trig.cos(heading);
	const Angles h{trig.asin(cr*sh), trig.atan2(-sr*sh, ch), trig.atan2(-sr, cr*ch)};
	const Angles f{trig.asin(-(cc*sr*sy + sc*cy)), trig.atan2(cr*sy, cc*cy - sc*sr*sy), trig.atan2(cc*sr*cy - sc*sy, cc*cr)};

	// Sleeve on the thigh, rod on the shin. Split extension evenly along
	// the sleeve's neutral axis so the middle stage never leaves either pin.
	const float p = (thigh-0.05f)*cu - 0.29f*su + (1.45f-shin)*cl - 0.1f*sl;
	const float q = (thigh-0.05f)*su + 0.29f*cu + (1.45f-shin)*sl + 0.1f*cl;
	const float jack = trig.atan2(q, p) + 0.169341212f;
	const float scale = std::sqrt(p*p + q*q) / 1.20284241f - 1;
	return {h, f, calf-hip, jack-hip, jack-calf, -0.101359333f*scale, -0.592818483f*scale};
}

inline Pose Sample(const Trig& trig, Motion m, float phase) {
	if (m.rate == 0) return {};
	const float x = -0.036f * trig.cos(2*PI*phase), y = 0.042f * trig.cos(4*PI*phase);
	const float left = phase < 0.25f ? phase + 0.75f : phase - 0.25f;
	const float right = left < 0.5f ? left + 0.5f : left - 0.5f;
	return {x, y, {Solve(trig, m, 1, left, x, y), Solve(trig, m, -1, right, x, y)}};
}

} // namespace KT1::Core::UnitScript::Burster

#endif
