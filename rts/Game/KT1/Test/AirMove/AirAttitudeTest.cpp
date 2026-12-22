/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core cases of an aircraft's attitude: the lean into a turn (MOV-016 v12 R3a) and the spin of a killed aircraft
// (MOV-014 v4 R5).
#include <cmath>
#include "Game/KT1/Core/AirMove/BankTarget.h"
#include "Game/KT1/Core/AirMove/FallTumble.h"
#include "Game/KT1/Test/KT1Test.h"

namespace AM = KT1::Core::AirMove;

namespace {
constexpr float DEG = 3.14159265f / 180.0f;
bool Near(float a, float b, float within) { return std::fabs(a - b) <= within; }
}

KT1_CASE("AIRMOVE-BANK-TARGET", "MOV-016-V: level when the aim point is ahead, arctan of the factor abeam or behind; a tail chase leans hard on a small correction") {
	const float factor = 2.2f;   // SF-MOV-16 air.bank_factor
	KT1_CHECK_EQ(AM::BankTarget(1.0f, factor, false), 0.0f);
	KT1_CHECK_EQ(AM::BankTarget(1.0f, factor, true), 0.0f);
	KT1_CHECK_EQ(AM::BankTarget(0.0f, factor, false), factor);
	KT1_CHECK_EQ(AM::BankTarget(-1.0f, factor, false), factor);
	KT1_CHECK_EQ(AM::BankTarget(-1.0f, factor, true), 10 * factor);
	// 10 degrees off the nose: 2.2 (1 - cos 10) = 0.0334, 1.9 degrees; tail chase 22 (1 - cos^8 10) = 2.5359, 68.5 degrees
	const float a = std::cos(10 * DEG);
	KT1_CHECK(Near(AM::BankTarget(a, factor, false), 0.0334f, 0.0005f));
	KT1_CHECK(Near(AM::BankTarget(a, factor, true), 2.5359f, 0.005f));
	KT1_CHECK(Near(std::atan(AM::BankTarget(a, factor, true)) / DEG, 68.5f, 0.2f));
	KT1_CHECK_EQ(AM::BankTarget(0.0f, 0.0f, true), 0.0f);
}

KT1_RATE_CASE("AIRMOVE-FALL-TUMBLE", "MOV-014-G: each body axis keeps its rate at death and gains a constant acceleration within the bound; kills differ") {
	const float fps = testCase.StepsPerSecond();
	const float bound = 20 * DEG / (fps * fps);
	const float draws[4][3] = {{0, 0.5f, 0.999f}, {0.25f, 0.75f, 0.1f}, {0.6f, 0.2f, 0.9f}, {0.5f, 0.5f, 0.5f}};
	float first[4] = {};
	for (int kill = 0; kill < 4; ++kill) {
		const AM::Axis accel{AM::DrawTumble(bound, draws[kill][0]), AM::DrawTumble(bound, draws[kill][1]), AM::DrawTumble(bound, draws[kill][2])};
		for (const float v: {accel.x, accel.y, accel.z}) KT1_CHECK(std::fabs(v) <= bound);
		first[kill] = accel.x;
		// turning at 30 degrees a second about the up axis at the moment of death
		AM::Axis rate{0, 30 * DEG / fps, 0};
		AM::Body body{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
		AM::Axis before{};
		const int frames = static_cast<int>(1.5f * fps);   // the fall from height 12
		for (int i = 0; i < frames; ++i) {
			const AM::Body last = body;
			body = AM::Turn(body, AM::StepSpin(rate, accel));
			const AM::Axis seen = AM::SpinBetween(last, body);
			if (i == 0) KT1_CHECK(Near(seen.y * fps / DEG, 30.0f, 1.0f));
			if (i > 0) {
				const float perSecond2 = fps * fps / DEG;
				KT1_CHECK(Near((seen.x - before.x) * perSecond2, accel.x * perSecond2, 1.0f));
				KT1_CHECK(Near((seen.y - before.y) * perSecond2, accel.y * perSecond2, 1.0f));
				KT1_CHECK(Near((seen.z - before.z) * perSecond2, accel.z * perSecond2, 1.0f));
			}
			before = seen;
		}
		KT1_CHECK(Near(AM::Dot(body.front, body.front), 1.0f, 1e-3f));
		KT1_CHECK(Near(AM::Dot(body.front, body.up), 0.0f, 1e-3f));
	}
	KT1_CHECK(first[0] != first[1] && first[1] != first[2]);
}
