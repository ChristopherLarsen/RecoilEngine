/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// CapPush (Core/Move/PushCap.h, used through SupComPushCap): step and push together stay within the limit, and a push that cancels the unit's own step is never cut
// (pathfix3 0dfa5c5886, pin-next10 PTH-002-B/D/E, PTH-004-F, MOV-018-F). Values worked by hand.

#include <cmath>

#include "Game/KT1/Core/Move/PushCap.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
namespace Cap = KT1::Core::Move::PushCap;
struct Push { float x, y, z; };
bool Near(float a, float b) { return std::fabs(a - b) < 1e-5f; }
}

KT1_CASE("PUSHCAP-CANCEL-KEPT", "a push that only cancels the unit's step is not cut, whatever the limit") {
	Push push = {-2.0f, 0.0f, 0.0f};
	Cap::CapPush(push, Push{2.0f, 0.0f, 0.0f}, 0.5f);
	KT1_CHECK(Near(push.x, -2.0f) && Near(push.z, 0.0f));
}

KT1_CASE("PUSHCAP-SUM-LIMIT", "top speed 1, limit 2: a full step and a sideways push end at twice top speed along their sum") {
	const Push step = {1.0f, 0.0f, 0.0f};
	Push push = {2.0f, 0.0f, 4.0f};              // sum (3, 4), length 5, cut to (1.2, 1.6)
	Cap::CapPush(push, step, Cap::TOTAL_FRACTION * 1.0f);
	KT1_CHECK(Near(push.x, 0.2f) && Near(push.z, 1.6f));
}

KT1_CASE("PUSHCAP-STANDING", "a standing unit is pushed at most twice its top speed") {
	Push push = {0.0f, 0.0f, 16.0f};
	Cap::CapPush(push, Push{}, Cap::TOTAL_FRACTION * 1.5f);
	KT1_CHECK(Near(push.x, 0.0f) && Near(push.z, 3.0f));
}

KT1_CASE("PUSHCAP-BEYOND-STEP", "a push back beyond the step moves the unit back by the limit at most") {
	Push push = {-5.0f, 0.0f, 0.0f};
	Cap::CapPush(push, Push{2.0f, 0.0f, 0.0f}, 0.5f);
	KT1_CHECK(Near(push.x, -4.0f));             // sum -3, cut to a step's length: 2 - 4 = -2
}

KT1_CASE("PUSHCAP-UNDER-LIMIT", "a push within the limit is left alone") {
	Push push = {0.2f, 0.0f, 0.1f};
	Cap::CapPush(push, Push{1.0f, 0.0f, 0.0f}, 2.0f);
	KT1_CHECK(push.x == 0.2f && push.z == 0.1f);
}

KT1_CASE("PUSHCAP-LONG-STEP", "a unit already over the limit keeps its own step: no push drags it back, and none speeds it up") {
	const Push step = {3.0f, 0.0f, 0.0f};
	Push none = {};
	Cap::CapPush(none, step, 2.0f);
	KT1_CHECK(none.x == 0.0f && none.z == 0.0f);
	Push push = {1.0f, 0.0f, 0.0f};
	Cap::CapPush(push, step, 2.0f);
	KT1_CHECK(Near(push.x, 0.0f) && Near(push.z, 0.0f));
}

// SIM-10HZ M20, M21: the steps after a refused one, as SupComGroundMoveType plays them: refused in step 0, then pushed, then it drives
KT1_RATE_CASE("PUSHCAP-REFUSED-STEP", "a refused step pushes the unit back as the original does at 10 steps a second, and as before at 30") {
	const int sps = testCase.StepsPerSecond();
	const float top = 60.0f / sps, brake = 40.0f / (sps * sps);   // 60 elmos a second, braking 40 a second squared
	float push = Cap::BackShare(sps) * top, back = 0;
	int steps = 0;
	if (Cap::Damped(sps)) {
		for (; push > 0 && !Cap::PushOver(push, top); ++steps) back += push = Cap::DampedPush(push, brake);
		KT1_CHECK(Near(back, 0.08f));                             // 0.6 kept to 0.48, less 0.4
	} else {
		back = push;
		steps = 1;
		KT1_CHECK(Near(back, 0.25f * top));
	}
	KT1_CHECK_EQ(steps, 1);                                       // it drives in the second step after the refused one
	KT1_CHECK_EQ(Cap::DampedPush(0.1f, 0.4f), 0.0f);              // a strong brake: it stands for that step, never the other way
	KT1_CHECK(!Cap::PushOver(0.1f * top * 0.99999f, top));        // the limit itself, rounded, still pushes
	KT1_CHECK(Cap::PushOver(0.1f * 0.7f * top, top));             // a unit slowed to 0.7 of its top speed drives at once
}
