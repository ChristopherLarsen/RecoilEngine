/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// SupComPushCap::CapPush: step and push together stay within the limit, and a push that cancels the unit's own step is never cut
// (pathfix3 0dfa5c5886, pin-next10 PTH-002-B/D/E, PTH-004-F, MOV-018-F). Values worked by hand.

#include <cmath>

#include "Game/KT1/Test/KT1Test.h"
#include "Sim/MoveTypes/SupComPushCap.h"

namespace {
bool Near(float a, float b) { return std::fabs(a - b) < 1e-5f; }
}

KT1_CASE("PUSHCAP-CANCEL-KEPT", "a push that only cancels the unit's step is not cut, whatever the limit") {
	float3 push(-2.0f, 0.0f, 0.0f);
	SupComPushCap::CapPush(push, float3(2.0f, 0.0f, 0.0f), 0.5f);
	KT1_CHECK(Near(push.x, -2.0f) && Near(push.z, 0.0f));
}

KT1_CASE("PUSHCAP-SUM-LIMIT", "top speed 1, limit 2: a full step and a sideways push end at twice top speed along their sum") {
	const float3 step(1.0f, 0.0f, 0.0f);
	float3 push(2.0f, 0.0f, 4.0f);              // sum (3, 4), length 5, cut to (1.2, 1.6)
	SupComPushCap::CapPush(push, step, SupComPushCap::TOTAL_FRACTION * 1.0f);
	KT1_CHECK(Near(push.x, 0.2f) && Near(push.z, 1.6f));
}

KT1_CASE("PUSHCAP-STANDING", "a standing unit is pushed at most twice its top speed") {
	float3 push(0.0f, 0.0f, 16.0f);
	SupComPushCap::CapPush(push, float3(), SupComPushCap::TOTAL_FRACTION * 1.5f);
	KT1_CHECK(Near(push.x, 0.0f) && Near(push.z, 3.0f));
}

KT1_CASE("PUSHCAP-BEYOND-STEP", "a push back beyond the step moves the unit back by the limit at most") {
	float3 push(-5.0f, 0.0f, 0.0f);
	SupComPushCap::CapPush(push, float3(2.0f, 0.0f, 0.0f), 0.5f);
	KT1_CHECK(Near(push.x, -4.0f));             // sum -3, cut to a step's length: 2 - 4 = -2
}

KT1_CASE("PUSHCAP-UNDER-LIMIT", "a push within the limit is left alone") {
	float3 push(0.2f, 0.0f, 0.1f);
	SupComPushCap::CapPush(push, float3(1.0f, 0.0f, 0.0f), 2.0f);
	KT1_CHECK(push.x == 0.2f && push.z == 0.1f);
}

KT1_CASE("PUSHCAP-LONG-STEP", "a unit already over the limit keeps its own step: no push drags it back, and none speeds it up") {
	const float3 step(3.0f, 0.0f, 0.0f);
	float3 none;
	SupComPushCap::CapPush(none, step, 2.0f);
	KT1_CHECK(none.x == 0.0f && none.z == 0.0f);
	float3 push(1.0f, 0.0f, 0.0f);
	SupComPushCap::CapPush(push, step, 2.0f);
	KT1_CHECK(Near(push.x, 0.0f) && Near(push.z, 0.0f));
}
