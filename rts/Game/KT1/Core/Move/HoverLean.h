/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the hover lean and wobble (03-064), engine-free and tested in Test/Move. Per-units inputs (banking
// slope, wobble factor/speed, max acceleration) are data, read by the caller, never hardcoded here. The lean banks
// the hull with this step's velocity change: target = dv * TILT_LEAD * (slope / maxAccel), and the tilt low-passes
// toward it (retain TILT_RETAIN, blend TILT_BLEND). The wobble is a slow random drift: every WOBBLE_REROLL_TICKS
// steps the target is re-rolled in [-factor, +factor] from the per-state LCG (advanced only then, so synced runs
// stay deterministic and the state saves); each step the offset accelerates toward the target (the acceleration
// capped at WOBBLE_ACCEL_FRAC of the wobble speed, the velocity at the wobble speed) and is retained by
// WOBBLE_RETAIN. Guards: maxAccel <= 0 or slope == 0 make the lean target zero (the original divides by zero
// there); factor == 0 zeroes the wobble target; speed <= 0 zeroes the acceleration and, via the velocity cap,
// the velocity. The state is x/z only: the y tilt and wobble targets are identically zero in the original and
// never exist here. These are laws of the original's tick, 0.1 s: StepFrame runs Step once per tick whatever the sim
// rate, with the velocity change of the whole tick, and between two ticks LeanX and LeanZ move the shown lean evenly.

#ifndef KT1_CORE_MOVE_HOVER_LEAN_H
#define KT1_CORE_MOVE_HOVER_LEAN_H

#include <cmath>

#include "Game/KT1/Core/Common/Rate.h"

namespace KT1::Core::Move::HoverLean {

inline constexpr float TILT_RETAIN = 0.81f;        // tilt kept per step (original 0.8)
inline constexpr float TILT_BLEND = 0.19f;         // tilt toward the target per step (original 0.2)
inline constexpr float TILT_LEAD = 10.5f;          // scales the velocity change into a tilt target (original 10)
inline constexpr int WOBBLE_REROLL_TICKS = 6;      // steps between target re-rolls (original 5)
inline constexpr float WOBBLE_ACCEL_FRAC = 0.104f; // acceleration cap as a share of the wobble speed (original 0.1)
inline constexpr float WOBBLE_RETAIN = 0.975f;     // wobble offset kept per step (original 0.98)

// the lean + wobble state, x/z only (the y parts are identically zero)
struct State {
#if defined(USING_CREG)
	// engine builds only (SupComGroundMoveType.h includes this after creg): creg like float3, bound in
	// SupComGroundMoveType.cpp. Engine-free tests see the plain struct; this header includes nothing of the engine.
	CR_DECLARE_STRUCT(State)
#endif
	float tiltX = 0.0f, tiltZ = 0.0f;         // lean tilt: added to the hull up-direction
	float wobOffX = 0.0f, wobOffZ = 0.0f;     // wobble offset: added to the hull up-direction beside the tilt
	float wobVelX = 0.0f, wobVelZ = 0.0f;     // wobble velocity: feeds the offset each step
	float wobTgtX = 0.0f, wobTgtZ = 0.0f;     // wobble target: re-rolled every WOBBLE_REROLL_TICKS steps
	float prevVelX = 0.0f, prevVelZ = 0.0f;   // the velocity at the last tick
	float fromX = 0.0f, fromZ = 0.0f;         // tilt + wobble offset before the last tick: what the shown lean moves from
	unsigned int rng = 0x9E3779B9u;          // LCG state, seeded by the caller from the unit id before the first step
};

// caps the length of (x, z) at maxLen (maxLen >= 0)
inline void CapLen(float& x, float& z, float maxLen) {
	const float len2 = x * x + z * z;
	if (len2 > maxLen * maxLen && len2 > 0.0f) {
		const float scale = maxLen / std::sqrt(len2);
		x *= scale;
		z *= scale;
	}
}

// next LCG value in [-1, 1); advanced only on re-roll ticks
inline float NextUnit(State& s) {
	s.rng = s.rng * 1664525u + 1013904223u;
	const float u = float(s.rng >> 8) * (1.0f / 16777216.0f);   // top 24 bits: [0, 1)
	return u * 2.0f - 1.0f;
}

// one move step: dv is this step's velocity change (x/z), tick the step counter (re-rolls at multiples of
// WOBBLE_REROLL_TICKS), slope/maxAccel the banking slope and max acceleration, wobFactor/wobSpeed the wobble
// factor and speed (0 = off, per the guards in the header note)
inline void Step(State& s, float dvx, float dvz, int tick, float slope, float maxAccel, float wobFactor, float wobSpeed) {
	float tgtX = 0.0f, tgtZ = 0.0f;
	if (maxAccel > 0.0f && slope != 0.0f) {
		const float rate = slope / maxAccel;
		tgtX = dvx * TILT_LEAD * rate;
		tgtZ = dvz * TILT_LEAD * rate;
	}
	s.tiltX = s.tiltX * TILT_RETAIN + tgtX * TILT_BLEND;
	s.tiltZ = s.tiltZ * TILT_RETAIN + tgtZ * TILT_BLEND;

	if (tick % WOBBLE_REROLL_TICKS == 0) {
		s.wobTgtX = (wobFactor == 0.0f)? 0.0f: NextUnit(s) * wobFactor;
		s.wobTgtZ = (wobFactor == 0.0f)? 0.0f: NextUnit(s) * wobFactor;
	}

	const float wspeed = (wobSpeed > 0.0f)? wobSpeed: 0.0f;
	float ax = s.wobTgtX - s.wobOffX;
	float az = s.wobTgtZ - s.wobOffZ;
	CapLen(ax, az, wspeed * WOBBLE_ACCEL_FRAC);
	s.wobVelX += ax;
	s.wobVelZ += az;
	CapLen(s.wobVelX, s.wobVelZ, wspeed);
	s.wobOffX = s.wobOffX * WOBBLE_RETAIN + s.wobVelX;
	s.wobOffZ = s.wobOffZ * WOBBLE_RETAIN + s.wobVelZ;
}

// sim steps in one tick of the original
inline int TickSteps() {
	constexpr float TICK_S = 0.1f;   // REQ CMD-002 v3 R1: seconds in one reference tick
	return Rate::Every(TICK_S);
}
inline bool TickDue(int frame) { return frame % TickSteps() == 0; }
inline bool RerollDue(int frame) { return frame % (TickSteps() * WOBBLE_REROLL_TICKS) == 0; }

// The lean law takes the velocity change in a reference tick divided by acceleration per second. Engine velocity is
// elmos a step and maxAcc elmos a step^2, so their ratio is in steps: times the step's duration it is the law's input.
inline void StepFrame(State& s, float vx, float vz, int frame, float slope, float maxAccel, float wobFactor, float wobSpeed) {
	if (!TickDue(frame)) return;
	s.fromX = s.tiltX + s.wobOffX;
	s.fromZ = s.tiltZ + s.wobOffZ;
	const float stepS = Rate::StepSeconds();
	Step(s, (vx - s.prevVelX) * stepS, (vz - s.prevVelZ) * stepS, frame / TickSteps(), slope, maxAccel, wobFactor, wobSpeed);
	s.prevVelX = vx;
	s.prevVelZ = vz;
}

// the lean shown in this step: the tick's own value in the last step before the next tick (always, at 10 steps a second)
inline float Shown(float from, float to, int frame) {
	const int n = TickSteps(), k = frame % n + 1;
	return (k >= n || from == to)? to: from + (to - from) * (static_cast<float>(k) / static_cast<float>(n));
}
inline float LeanX(const State& s, int frame) { return Shown(s.fromX, s.tiltX + s.wobOffX, frame); }
inline float LeanZ(const State& s, int frame) { return Shown(s.fromZ, s.tiltZ + s.wobOffZ, frame); }

} // namespace KT1::Core::Move::HoverLean

#endif
