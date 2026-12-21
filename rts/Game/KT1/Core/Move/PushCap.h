/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the cap on a frame's collision push, engine-free and tested in Test/Pathing. Used by
// rts/Sim/MoveTypes/SupComPushCap.h, which adds the mod options. V is any vector with float x and z (float3 in the engine).

#ifndef KT1_CORE_MOVE_PUSH_CAP_H
#define KT1_CORE_MOVE_PUSH_CAP_H

#include <algorithm>
#include <cmath>

namespace KT1::Core::Move::PushCap {

// the part of the push that cancels the unit's own step is kept whole (capped, a mover at full speed crept through an idle or
// enemy unit: pin-next10 PTH-002-B/D/E, PTH-004-F, MOV-018-F); only the rest (sideways, or beyond the step) is limited to `limit`
template <typename V>
inline void CapPush(V& push, const V& step, float limit) {
	const float stepLen = std::sqrt(step.x * step.x + step.z * step.z);
	const float len = std::sqrt(push.x * push.x + push.z * push.z);
	if (len <= limit || len <= 0.0f)
		return;

	float keepX = 0.0f, keepZ = 0.0f;
	if (stepLen > 0.0f) {
		const float sx = step.x / stepLen, sz = step.z / stepLen;
		const float along = push.x * sx + push.z * sz;
		if (along < 0.0f) {
			const float cancel = std::min(-along, stepLen);
			keepX = -sx * cancel;
			keepZ = -sz * cancel;
		}
	}
	float restX = push.x - keepX, restZ = push.z - keepZ;
	const float restLen = std::sqrt(restX * restX + restZ * restZ);
	if (restLen > limit && restLen > 0.0f) {
		const float k = limit / restLen;
		restX *= k;
		restZ *= k;
	}
	push.x = keepX + restX;
	push.z = keepZ + restZ;
}

} // namespace KT1::Core::Move::PushCap

#endif
