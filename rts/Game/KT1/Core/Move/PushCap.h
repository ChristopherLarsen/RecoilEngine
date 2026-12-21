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

} // namespace KT1::Core::Move::PushCap

#endif
