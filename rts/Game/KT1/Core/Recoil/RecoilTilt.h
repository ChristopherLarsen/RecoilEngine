/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the recoil hull tilt (03-068), engine-free and tested in Test/Recoil. The original does not push a unit
// backwards: an impulse's part along the unit's forward direction is thrown away, and the sideways/up remainder,
// scaled by the blend, feeds a stored recoil vector. Each motion step (the vertical part of both vectors is zero,
// which the 2D state below has by construction) the recoil vector is damped, added to the tilt offset, and pulled
// back by the tilt offset times the stability. The hull up-direction is (0,1,0) plus the tilt offset, normalised,
// so the hull wobbles and settles level; there is no position push. The values are the original's
// defaults, as are the projection and spring rules. 03-089 adds the
// hull up normal (UpNormal) for the surface-ship water snap and the turn bank (TurnRoll, the B_BANK rule of
// UnitAnim) for the piece rock; the turn deadband is ours at 0.0105.
// The spring is a law of the original's tick, 0.1 s: StepFrame runs it once a tick whatever the sim rate, and between
// two ticks the shown tilt moves evenly. PARITY (faf-re unit/CUnitMotion.cpp:4568, from :2021 and :2629): only the snap to
// the water runs the spring, so it is for what moves on the water, each tick, and once for a unit that enters the water
// over a layer transition. The snap to the ground (:4615-4700; land units, and hover units at :1947) never
// steps it: there the impulses gather in the recoil vector and do not reach the hull. It shows the tilt of a hover unit
// only, whose lean (HoverLean.h) is in the same rx, rz.

#ifndef KT1_CORE_RECOIL_RECOIL_TILT_H
#define KT1_CORE_RECOIL_RECOIL_TILT_H

#include <cmath>

#include "Game/KT1/Core/Common/Rate.h"

namespace KT1::Core::Recoil {

inline constexpr float TICK_S = 0.1f;   // REQ CMD-002 v3 R1: seconds in one reference tick
// PARITY: the original's own values, which the owner allows for now; to be changed before release
inline constexpr float BLEND = 0.1f;        // faf-re unit/CUnitMotion.cpp:52, 1409-1411
inline constexpr float DAMPING = 0.5f;      // faf-re resource/blueprints/RUnitBlueprint.cpp:365, RollDamping
inline constexpr float STABILITY = 0.2f;    // :366, RollStability
inline constexpr float TURN_DEADBAND = 0.0105f;   // the turn rate under which TurnRoll banks nothing

// the tilt state, x/z only (the y parts are the ones each step zeroes)
struct Tilt {
#if defined(USING_CREG)
	// engine builds only (SupComGroundMoveType.h includes this after creg): creg like float3, bound in
	// SupComGroundMoveType.cpp. Engine-free tests see the plain struct; this header includes nothing of the engine.
	CR_DECLARE_STRUCT(Tilt)
#endif
	float rx = 0, rz = 0;   // tilt offset: added to the hull up-direction
	float vx = 0, vz = 0;   // recoil vector: receives impulses, feeds the tilt offset each step
	float fromX = 0, fromZ = 0;   // the whole offset (with a hover unit's wobble) before the last tick: what the shown one moves from
};

// adds an impulse in world axes to the recoil vector: the part along the forward direction (any non-zero length;
// the caller passes the unit's forward) is removed, the remainder scaled by blend is added. The remainder's y is
// dropped: the next Step zeroes the vertical part before it can move the tilt offset, so it is never kept.
inline void Add(Tilt& t, float ix, float iy, float iz, float fx, float fy, float fz, float blend) {
	float remX = ix, remZ = iz;
	const float len2 = fx * fx + fy * fy + fz * fz;
	if (len2 > 0.0f) {
		const float along = (ix * fx + iy * fy + iz * fz) / len2;
		remX -= fx * along;
		remZ -= fz * along;
	}
	t.vx += remX * blend;
	t.vz += remZ * blend;
}

// one motion step: damp the recoil vector, add it to the tilt offset, then spring back by the updated offset
inline void Step(Tilt& t, float damping, float stability) {
	const float keep = 1.0f - damping;
	t.vx *= keep;
	t.vz *= keep;
	t.rx += t.vx;
	t.rz += t.vz;
	t.vx -= t.rx * stability;
	t.vz -= t.rz * stability;
}

// sim steps in one tick of the original
inline int TickSteps() { return Rate::Every(TICK_S); }
inline bool TickDue(int frame) { return frame % TickSteps() == 0; }

// a unit that does not hover; onWater: it moves on the water, so the spring runs. Else the tilt stays as it is
inline void StepFrame(Tilt& t, int frame, bool onWater) {
	if (!TickDue(frame)) return;
	t.fromX = t.rx;
	t.fromZ = t.rz;
	if (onWater) Step(t, DAMPING, STABILITY);
}

// the one step of a unit whose layer changes from land to water; the shown tilt moves on to it from where it is
inline void EnterWater(Tilt& t) { Step(t, DAMPING, STABILITY); }

// nothing moves it and nothing shows: every later step leaves it so
inline bool AtRest(const Tilt& t) {
	return t.rx == 0.0f && t.rz == 0.0f && t.vx == 0.0f && t.vz == 0.0f && t.fromX == 0.0f && t.fromZ == 0.0f;
}

// the offset shown in this step: the tick's own value in the last step before the next tick (always, at 10 steps a second)
inline float Shown(float from, float to, int frame) {
	const int n = TickSteps(), k = frame % n + 1;
	return (k >= n || from == to)? to: from + (to - from) * (static_cast<float>(k) / static_cast<float>(n));
}
inline Tilt ShownTilt(const Tilt& t, int frame) { return {Shown(t.fromX, t.rx, frame), Shown(t.fromZ, t.rz, frame)}; }

// the hull up normal: (rx, 1, rz) normalised. The length is at least 1, so no zero guard is needed; a zero tilt
// gives exactly (0, 1, 0)
inline void UpNormal(const Tilt& t, float out[3]) {
	const float len = std::sqrt(t.rx * t.rx + 1.0f + t.rz * t.rz);
	out[0] = t.rx / len;
	out[1] = 1.0f / len;
	out[2] = t.rz / len;
}

// the turn bank of UnitAnim's B_BANK body: a share of cap growing with the turn rate up to bankRate, banked
// against the turn (a positive turn rolls negative), and nothing under the deadband. A bankRate that is not
// positive banks in full, as the division in the original rule would saturate at the cap
inline float TurnRoll(float turn, float cap, float bankRate) {
	const float mag = turn < 0.0f ? -turn : turn;
	if (mag < TURN_DEADBAND)
		return 0.0f;
	float share = bankRate > 0.0f ? mag / bankRate : 1.0f;
	if (share > 1.0f)
		share = 1.0f;
	return (turn > 0.0f ? -1.0f : 1.0f) * cap * share;
}

} // namespace KT1::Core::Recoil

#endif
