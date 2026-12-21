/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// SupComPushCap::CapPush: the part of a collision push that cancels the unit's own step is kept whole; only the rest is capped
// (pathfix3 0dfa5c5886, pin-next10 PTH-002-B/D/E, PTH-004-F, MOV-018-F). Values worked by hand.

#include <cmath>

#include "Game/KT1/Test/KT1Test.h"
#include "Sim/MoveTypes/SupComPushCap.h"

KT1_CASE("PUSHCAP-CANCEL-KEPT", "a push that only cancels the unit's step is not capped") {
	float3 push(-2.0f, 0.0f, 0.0f);
	const float3 step(2.0f, 0.0f, 0.0f);
	SupComPushCap::CapPush(push, step, 0.5f);
	KT1_CHECK(std::fabs(push.x + 2.0f) < 1e-5f && std::fabs(push.z) < 1e-5f);
}

KT1_CASE("PUSHCAP-REST-CAPPED", "the sideways part of a push is capped, the cancelling part stays") {
	float3 push(-2.0f, 0.0f, 3.0f);
	const float3 step(2.0f, 0.0f, 0.0f);
	SupComPushCap::CapPush(push, step, 0.5f);
	KT1_CHECK(std::fabs(push.x + 2.0f) < 1e-5f && std::fabs(push.z - 0.5f) < 1e-5f);
}

KT1_CASE("PUSHCAP-BEYOND-STEP", "the part beyond the step length is capped") {
	float3 push(-5.0f, 0.0f, 0.0f);
	const float3 step(2.0f, 0.0f, 0.0f);
	SupComPushCap::CapPush(push, step, 0.5f);
	KT1_CHECK(std::fabs(push.x + 2.5f) < 1e-5f);
}

KT1_CASE("PUSHCAP-UNDER-LIMIT", "a push under the limit is left alone") {
	float3 push(0.2f, 0.0f, 0.1f);
	SupComPushCap::CapPush(push, float3(1.0f, 0.0f, 0.0f), 0.5f);
	KT1_CHECK(std::fabs(push.x - 0.2f) < 1e-6f && std::fabs(push.z - 0.1f) < 1e-6f);
}
