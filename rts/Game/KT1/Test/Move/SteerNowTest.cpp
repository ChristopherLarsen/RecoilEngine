/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move/SteerNow.h, engine-free: a unit steers by this step's direction (RR trial 3, BACKUP-NEAR).

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/SteerNow.h"

#include <cmath>

using namespace KT1::Core::Move;

namespace {
struct Dir { float x, z; };
Dir Way(float degrees) { return {std::sin(degrees * 0.0174532925f), std::cos(degrees * 0.0174532925f)}; }
short Of(const Dir& d) { return short(int(std::lround(std::atan2(d.x, d.z) * 10430.378f))); }
float Steer(const Dir& asked, const Dir& answer, const Dir& now, const Dir& nose) { return SteerHeading(asked, answer, now, nose, Of, false) / 182.044f; }
bool Near(float a, float b) { return std::fabs(a - b) < 0.05f; }
}

KT1_CASE("MOVE-STEER-RAMP", "a path cannot turn a rolling unit back while its tail is still in the door") {
	const auto hold = [](float remaining, float speed, bool temporary = true, bool ship = false) {
		return FinishingRamp(temporary, ship, 0, -remaining, 0, -speed, 8);
	};
	KT1_CHECK(hold(36 - 20.52f, 0.5f)); // L24519, order 0
	KT1_CHECK(hold(36 - 22.04f, 0.5f)); // L24519, order 3
	KT1_CHECK(FinishingRamp(true, false, 13, 0, 0.5f, 0, 8));
	KT1_CHECK(!hold(8, 0.5f));
	KT1_CHECK(!hold(15, 0));
	KT1_CHECK(!hold(15, -0.5f));
	KT1_CHECK(!hold(100, 0.5f));
	KT1_CHECK(!hold(15, 0.5f, false));
	KT1_CHECK(!hold(15, 0.5f, true, true));
}

KT1_CASE("MOVE-STEER-FACTORY", "factory rollout uses the cached answer until a normal order takes over") {
	const Dir asked = Way(45), answer = Way(60), now = Way(-20), nose = Way(5);
	KT1_CHECK(SteerHeading(asked, answer, now, nose, Of, true) == Of(answer));
	KT1_CHECK(SteerHeading(asked, answer, Dir{0, 0}, nose, Of, true) == Of(answer));
	KT1_CHECK(Near(Steer(asked, answer, now, nose), -5));
	KT1_CHECK(Near(Steer(asked, answer, Dir{0, 0}, nose), 5));
}

KT1_CASE("MOVE-STEER-NEW-ORDER", "the first step of an order steers for its own point, not for the last order's direction and not for none") {
	const Dir none{0, 0};
	KT1_CHECK(Near(Steer(none, none, Way(0), Way(10)), 0));        // it never drove: before, a heading read out of no direction
	KT1_CHECK(Near(Steer(Way(90), Way(90), Way(20), Way(10)), 20));
	KT1_CHECK(Near(Steer(Way(90), Way(90), none, Way(10)), 10));   // on its point already: it keeps its nose
}

KT1_CASE("MOVE-STEER-KEEPS-AVOIDANCE", "the turn the avoidance asks for is kept, over the seam of the heading as well") {
	KT1_CHECK(Near(Steer(Way(20), Way(35), Way(20), Way(0)), 35));
	KT1_CHECK(Near(Steer(Way(20), Way(35), Way(22), Way(0)), 37));
	KT1_CHECK(Near(Steer(Way(175), Way(-175), Way(-178), Way(0)), -168));
}
