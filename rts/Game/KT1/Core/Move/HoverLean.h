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
#include "Game/KT1/Core/Recoil/RecoilTilt.h"

namespace KT1::Core::Move::HoverLean {

// PARITY (faf-re unit/CUnitMotion.cpp:87-95): the original's own values, which the owner allows for now; to be changed before release
inline constexpr float TILT_RETAIN = 0.8f;        // tilt kept per tick
inline constexpr float TILT_BLEND = 0.2f;         // tilt toward the target per tick
inline constexpr float TILT_LEAD = 10.0f;         // scales the velocity change into a tilt target
inline constexpr int WOBBLE_REROLL_TICKS = 5;     // ticks between target re-rolls
inline constexpr float WOBBLE_ACCEL_FRAC = 0.1f;  // acceleration cap as a share of the wobble speed
inline constexpr float WOBBLE_RETAIN = 0.98f;     // wobble offset kept per tick

using Recoil::Tilt;

// the wobble state, x/z only (the y parts are identically zero). The lean itself is in the unit's one tilt vector (RecoilTilt.h)
struct State {
#if defined(USING_CREG)
	// engine builds only (SupComGroundMoveType.h includes this after creg): creg like float3, bound in
	// SupComGroundMoveType.cpp. Engine-free tests see the plain struct; this header includes nothing of the engine.
	CR_DECLARE_STRUCT(State)
#endif
	float wobOffX = 0.0f, wobOffZ = 0.0f;     // wobble offset: added to the hull up-direction beside the tilt
	float wobVelX = 0.0f, wobVelZ = 0.0f;     // wobble velocity: feeds the offset each step
	float wobTgtX = 0.0f, wobTgtZ = 0.0f;     // wobble target: re-rolled every WOBBLE_REROLL_TICKS steps
	float prevVelX = 0.0f, prevVelZ = 0.0f;   // the velocity at the last tick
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

// one tick: dv is its velocity change (x/z, distance a tick), tick the tick counter (re-rolls at multiples of
// WOBBLE_REROLL_TICKS), slope/maxAccel the banking slope and max acceleration (a second squared), wobFactor/wobSpeed the wobble
// factor and speed (0 = off, per the guards in the header note)
inline void Step(State& s, Tilt& t, float dvx, float dvz, int tick, float slope, float maxAccel, float wobFactor, float wobSpeed) {
	float tgtX = 0.0f, tgtZ = 0.0f;
	if (maxAccel > 0.0f && slope != 0.0f) {
		const float rate = slope / maxAccel;
		tgtX = dvx * TILT_LEAD * rate;
		tgtZ = dvz * TILT_LEAD * rate;
	}
	t.rx = t.rx * TILT_RETAIN + tgtX * TILT_BLEND;
	t.rz = t.rz * TILT_RETAIN + tgtZ * TILT_BLEND;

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

using Recoil::TickDue;
using Recoil::TickSteps;
inline bool RerollDue(int frame) { return frame % (TickSteps() * WOBBLE_REROLL_TICKS) == 0; }

// PARITY (faf-re unit/CUnitMotion.cpp:1907-1912, 2891-2896; ai/CAiPathSpline.cpp:37, 133): the lean law takes the change of the
// velocity in distance a tick, over the acceleration a second squared, so full acceleration leans toward a tenth of the slope. Engine
// velocity is elmos a step and maxAcc elmos a step^2: their ratio, in steps, times the step's and the tick's seconds is the law's input.
// It runs on while the layer changes: only the move step returns early then (:2710-2713), lean and wobble (:1905-1942) ask nothing of it.
inline void StepFrame(State& s, Tilt& t, float vx, float vz, int frame, float slope, float maxAccel, float wobFactor, float wobSpeed) {
	if (!TickDue(frame)) return;
	t.fromX = t.rx + s.wobOffX;
	t.fromZ = t.rz + s.wobOffZ;
	const float toLaw = Rate::StepSeconds() * Recoil::TICK_S;
	Step(s, t, (vx - s.prevVelX) * toLaw, (vz - s.prevVelZ) * toLaw, frame / TickSteps(), slope, maxAccel, wobFactor, wobSpeed);
	s.prevVelX = vx;
	s.prevVelZ = vz;
}

// the tick of a unit that is held still (immobile or stunned): lean and wobble stand (PARITY:faf-re unit/CUnitMotion.cpp:1905-1948: they
// are in the hover unit's own move step, which such a unit does not take). The velocity is still noted,
// as the unit brakes to a stop (:4404-4411, 2817, 2825, 2846: the common step runs, without waypoints, and sets the previous velocity to
// the braked one, or to zero), so let go it leans on from where it was, without a jolt
inline void HoldFrame(State& s, Tilt& t, float vx, float vz, int frame) {
	if (!TickDue(frame)) return;
	t.fromX = t.rx + s.wobOffX;
	t.fromZ = t.rz + s.wobOffZ;
	s.prevVelX = vx;
	s.prevVelZ = vz;
}

// a hull that has leaned back so far that no one sees the rest. Until then a unit that has stopped still takes every step: at half rate
// it would miss half of the ticks and right itself at half the original's pace
inline constexpr float SETTLED = 1e-4f;   // DESIGN: of the up direction, 0.006 degrees
inline bool Settled(const Tilt& t) { return std::fabs(t.rx) <= SETTLED && std::fabs(t.rz) <= SETTLED; }

// lean and wobble together, as shown in this step
inline float LeanX(const State& s, const Tilt& t, int frame) { return Recoil::Shown(t.fromX, t.rx + s.wobOffX, frame); }
inline float LeanZ(const State& s, const Tilt& t, int frame) { return Recoil::Shown(t.fromZ, t.rz + s.wobOffZ, frame); }

// what the snap to the ground adds to the ground normal. PARITY (faf-re unit/CUnitMotion.cpp:4643, 4691-4700): a hover unit's tilt and
// wobble in one sum, and nothing for any other: the tilt a floating unit brings ashore is kept, and shows when it is on the water again
inline Tilt ShownOnGround(bool hover, const State& s, const Tilt& t, int frame) {
	return hover ? Tilt{LeanX(s, t, frame), LeanZ(s, t, frame)} : Tilt{};
}

} // namespace KT1::Core::Move::HoverLean

#endif
