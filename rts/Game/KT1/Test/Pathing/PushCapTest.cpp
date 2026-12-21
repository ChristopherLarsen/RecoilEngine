/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// CapPush (Core/Move/PushCap.h, used through SupComPushCap): the part of a collision push that cancels the unit's own step is
// kept whole; only the rest is capped (pathfix3 0dfa5c5886, pin-next10 PTH-002-B/D/E, PTH-004-F, MOV-018-F). Values worked by hand.

#include <cmath>

#include "Game/KT1/Core/Move/PushCap.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
struct Push { float x, y, z; };
} // namespace

KT1_CASE("PUSHCAP-CANCEL-KEPT", "a push that only cancels the unit's step is not capped") {
	Push push = {-2.0f, 0.0f, 0.0f};
	const Push step = {2.0f, 0.0f, 0.0f};
	KT1::Core::Move::PushCap::CapPush(push, step, 0.5f);
	KT1_CHECK(std::fabs(push.x + 2.0f) < 1e-5f && std::fabs(push.z) < 1e-5f);
}

KT1_CASE("PUSHCAP-REST-CAPPED", "the sideways part of a push is capped, the cancelling part stays") {
	Push push = {-2.0f, 0.0f, 3.0f};
	const Push step = {2.0f, 0.0f, 0.0f};
	KT1::Core::Move::PushCap::CapPush(push, step, 0.5f);
	KT1_CHECK(std::fabs(push.x + 2.0f) < 1e-5f && std::fabs(push.z - 0.5f) < 1e-5f);
}

KT1_CASE("PUSHCAP-BEYOND-STEP", "the part beyond the step length is capped") {
	Push push = {-5.0f, 0.0f, 0.0f};
	const Push step = {2.0f, 0.0f, 0.0f};
	KT1::Core::Move::PushCap::CapPush(push, step, 0.5f);
	KT1_CHECK(std::fabs(push.x + 2.5f) < 1e-5f);
}

KT1_CASE("PUSHCAP-UNDER-LIMIT", "a push under the limit is left alone") {
	Push push = {0.2f, 0.0f, 0.1f};
	KT1::Core::Move::PushCap::CapPush(push, Push{1.0f, 0.0f, 0.0f}, 0.5f);
	KT1_CHECK(std::fabs(push.x - 0.2f) < 1e-6f && std::fabs(push.z - 0.1f) < 1e-6f);
}
