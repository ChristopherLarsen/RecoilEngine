/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core cases of the aim ahead of a moving target (MOV-016 R2).
#include <cmath>
#include "Game/KT1/Core/AirMove/TargetLead.h"
#include "Game/KT1/Test/KT1Test.h"

namespace AM = KT1::Core::AirMove;

namespace {
constexpr float DEG = 3.14159265f / 180.0f;
bool Near(float a, float b, float within) { return std::fabs(a - b) <= within; }
}

KT1_CASE("AIRMOVE-TARGET-LEAD", "MOV-016-A: a target driving straight is led by its travel, a turning one along its curve, a standing one not at all") {
	const auto stand = AM::TargetLead(0.0f, 0.0f, 1.0f, 0.0f, 30.0f);
	KT1_CHECK_EQ(stand.x, 0.0f);
	KT1_CHECK_EQ(stand.z, 0.0f);

	const auto straight = AM::TargetLead(0.5f, -0.25f, 1.0f, 0.0f, 90.0f);
	KT1_CHECK(Near(straight.x, 45.0f, 0.001f));
	KT1_CHECK(Near(straight.z, -22.5f, 0.001f));

	// a part of a frame counts for its share
	KT1_CHECK(Near(AM::TargetLead(2.0f, 0.0f, 1.0f, 0.0f, 2.5f).x, 5.0f, 0.001f));

	// 3 degrees a frame for 30 frames: a quarter circle from +z towards +x, both ways the radius 1 / (3 degrees)
	const auto turn = AM::TargetLead(0.0f, 1.0f, std::cos(3 * DEG), std::sin(3 * DEG), 30.0f);
	const float radius = 1.0f / (3 * DEG);
	KT1_CHECK(Near(turn.x, radius, 0.6f));
	KT1_CHECK(Near(turn.z, radius, 0.6f));
}
