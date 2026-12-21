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
