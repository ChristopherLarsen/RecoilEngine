/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core cases of a hovering aircraft's turn (N49), against the original's steps worked by hand.
#include <algorithm>
#include <cmath>
#include "Game/KT1/Core/AirMove/TurnSpring.h"
#include "Game/KT1/Test/KT1Test.h"

namespace AM = KT1::Core::AirMove;

namespace {
constexpr float QUARTER = 1.5707963f;

struct Turner {
	float kTurn, damping, angle = 0, rate = 0, most = 0;
	/// so many of the original's ticks toward `goal`, in frames of 1 / fps
	void Ticks(int n, float goal, int fps) {
		for (int t = 0; t < n; ++t) {
			const float accel = AM::TurnAccel(goal - angle, rate, kTurn, damping);
			for (int i = 0; i < fps / 10; ++i) angle += AM::StepTurn(rate, accel, 1.0f / fps);
			most = std::max(most, angle);
		}
	}
};
bool Near(float a, float b, float by) { return std::fabs(a - b) <= by; }
} // namespace

KT1_RATE_CASE("AIRMOVE-TURN-SPRING", "N49: a gunship's quarter turn (KTurn 0.8, KTurnDamping 1.5) takes the original's steps at any frame rate") {
	// tick 1: accel 0.8 x 1.570796 = 1.256637, rate 0.125664, turned 0.006283
	// tick 2: accel 0.8 x 1.564513 - 1.5 x 0.125664 = 1.063115, rate 0.231975, turned 0.017882 more
	Turner g{0.8f, 1.5f};
	g.Ticks(1, QUARTER, testCase.StepsPerSecond());
	KT1_CHECK(Near(g.angle, 0.006283f, 2e-5f) && Near(g.rate, 0.125664f, 2e-5f));
	g.Ticks(1, QUARTER, testCase.StepsPerSecond());
	KT1_CHECK(Near(g.angle, 0.024165f, 2e-5f) && Near(g.rate, 0.231975f, 2e-5f));
	g.Ticks(98, QUARTER, testCase.StepsPerSecond());
	KT1_CHECK(Near(g.angle, QUARTER, 0.005f));          // there after 10 s
	KT1_CHECK(g.most < QUARTER * 1.02f);                // and hardly past it on the way
}

KT1_RATE_CASE("AIRMOVE-TURN-KINDS", "N49: a circling gunship (KTurn x 3) and a drone (3, 3) turn faster, the saucer giant (1, 10) far slower") {
	Turner gunship{0.8f, 1.5f}, circling{0.8f * 3, 1.5f}, drone{3, 3}, saucer{1, 10};
	for (Turner* t : {&gunship, &circling, &drone, &saucer}) t->Ticks(10, QUARTER, testCase.StepsPerSecond());
	KT1_CHECK(circling.angle > 2 * gunship.angle);
	KT1_CHECK(drone.angle > 1.5f * gunship.angle);
	KT1_CHECK(saucer.angle < 0.5f * gunship.angle);
	KT1_CHECK(Near(saucer.rate, 0.1f * (QUARTER - saucer.angle), 0.005f));   // damping 10 leaves no swing: a tenth of the error a second
	drone.Ticks(40, QUARTER, testCase.StepsPerSecond());
	KT1_CHECK(Near(drone.angle, QUARTER, 0.01f) && Near(drone.rate, 0, 0.02f));   // and comes to rest
}

KT1_RATE_CASE("AIRMOVE-TURN-SATELLITE", "the satellite (1, 10) and the flying fortress come round slowly: half of any turn in 7 s, nine tenths in 23 s, never past it") {
	for (const float turn : {0.5f, QUARTER, 3.0f}) {
		Turner s{1, 10};
		s.Ticks(70, turn, testCase.StepsPerSecond());
		KT1_CHECK(Near(s.angle, 0.5f * turn, 0.02f * turn));
		s.Ticks(160, turn, testCase.StepsPerSecond());
		KT1_CHECK(Near(s.angle, 0.9f * turn, 0.02f * turn));
		s.Ticks(600, turn, testCase.StepsPerSecond());
		KT1_CHECK(Near(s.angle, turn, 0.01f * turn) && s.most <= turn);
	}
}
