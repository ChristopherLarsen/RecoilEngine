/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the limit on a frame's collision push, engine-free and tested in Test/Pathing. Used by
// rts/Sim/MoveTypes/SupComPushCap.h, which adds the mod options. V is any vector with float x and z (float3 in the engine).

#ifndef KT1_CORE_MOVE_PUSH_CAP_H
#define KT1_CORE_MOVE_PUSH_CAP_H

#include <algorithm>
#include <cmath>

namespace KT1::Core::Move::PushCap {

// PARITY: a pushed unit's own movement and the push together are at most twice its top speed (community patched original: 0.2 of
// the speed per second in a tick of 0.1 s)
constexpr float TOTAL_FRACTION = 2.0f;

// step plus push is cut to `limit` in length, its direction kept. A push that cancels the unit's own step makes the sum smaller, so
// it is never cut (cut, a mover at full speed crept through an idle or enemy unit: pin-next10 PTH-002-B/D/E, PTH-004-F, MOV-018-F).
// A step longer than the limit is the unit's own: only the push is refused.
template <typename V>
inline void CapPush(V& push, const V& step, float limit) {
	if (push.x == 0.0f && push.z == 0.0f)
		return;
	const float stepLen = std::sqrt(step.x * step.x + step.z * step.z);
	const float most = std::max(limit, stepLen);
	const float x = step.x + push.x, z = step.z + push.z;
	const float len = std::sqrt(x * x + z * z);
	if (len <= most)
		return;
	push.x = x * (most / len) - step.x;
	push.z = z * (most / len) - step.z;
}

// A step refused by a structure (M20P in sim-10hz-sites.tsv). Speeds are a step's, times whole ticks of the original.
// PARITY: faf-re unit/CUnitMotion.cpp: in the refused tick the unit stays and its velocity turns back along that step, a hundredth
// of its top speed a second (:71, 2897-2915); each tick after it keeps 0.8 of the velocity (:69), loses at most a tick's braking
// and moves by the rest (:2779); it drives again once it is slower than a hundredth of the blueprint's top speed a second
// (ai/CAiSteeringImpl.cpp:1459). A hundredth of a second's way is a tenth of a tick's.
constexpr int TICKS_A_SECOND = 10;   // PARITY: the original's steps
constexpr float TICK_SHARE = 0.1f, TICK_KEEP = 0.8f;
constexpr float SLACK = 1e-4f;       // DESIGN: a push of just the limit is not under it, whatever the rounding of its direction

constexpr int TickSteps(int stepsPerSecond) { return stepsPerSecond > TICKS_A_SECOND ? stepsPerSecond / TICKS_A_SECOND : 1; }
// the pushed unit drives again
constexpr bool PushOver(float speed, float topSpeed) { return speed < topSpeed * (TICK_SHARE * (1.0f - SLACK)); }
// the speed left for this tick's push; brake: what a step's speed loses in a tick
constexpr float DampedPush(float speed, float brake) {
	const float kept = speed * TICK_KEEP;
	return kept > brake ? kept - brake : 0.0f;
}

// The push goes by whole ticks of the original at any rate. `step` counts from the refused one, 0: the unit stands to the end of
// that tick, then moves by the push in each step.
constexpr bool PushStands(int step, int stepsPerSecond) { return step < TickSteps(stepsPerSecond); }
// the push in this step: it changes in the first step of a tick. brake: the braking a step's speed takes in one step.
constexpr float PushSpeed(int step, float speed, float brake, int stepsPerSecond) {
	const int tick = TickSteps(stepsPerSecond);
	return (step >= tick && step % tick == 0) ? DampedPush(speed, brake * static_cast<float>(tick)) : speed;
}
// the last step of a tick: the unit may drive again in the next one
constexpr bool TickEnds(int step, int stepsPerSecond) { return (step + 1) % TickSteps(stepsPerSecond) == 0; }

} // namespace KT1::Core::Move::PushCap

#endif
