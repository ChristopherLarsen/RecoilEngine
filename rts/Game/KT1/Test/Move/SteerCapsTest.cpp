/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move SteerCaps: the path-corner and turn-circle caps and the travel turn step (recheck 03-100 #2, #3).

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Core/Move/SteerCaps.h"

using namespace KT1::Core::Move;

static bool Near(float a, float b, float tol) { return std::fabs(a - b) <= tol; }

KT1_CASE("MOVE-STEERCAP-CORNER", "a path bend caps the speed at turnRate x arrival / (sec(d/2) - 1); straight on: no cap; braking room raises it") {
	// straight on and a 5 deg bend: no cap
	KT1_CHECK_EQ(PathCornerCap(1.0f, 0.0f, 1.0f, 0.0f, 8.0f, 0.1f), 0.0f);
	KT1_CHECK_EQ(PathCornerCap(1.0f, 0.0f, 0.9961947f, 0.0871557f, 8.0f, 0.1f), 0.0f);
	// a right angle: sec(45 deg) - 1 = 0.41421, r = 8 / 0.41421 = 19.31, cap = 1.931
	KT1_CHECK(Near(PathCornerCap(1.0f, 0.0f, 0.0f, 1.0f, 8.0f, 0.1f), 1.9314f, 1e-3f));
	// a sharper bend caps lower than a gentler one
	KT1_CHECK(PathCornerCap(1.0f, 0.0f, -0.7071068f, 0.7071068f, 8.0f, 0.1f) < PathCornerCap(1.0f, 0.0f, 0.7071068f, 0.7071068f, 8.0f, 0.1f));
	// a full reversal: the cos(d/2) floor gives sec - 1 = 19, r = 8 / 19 under the 1 elmo floor: cap = turnRate
	KT1_CHECK(Near(PathCornerCap(1.0f, 0.0f, -1.0f, 0.0f, 8.0f, 0.1f), 0.1f, 1e-6f));
	// braking: at the point the cap itself; 10 elmos out at 0.05/frame^2: sqrt(1 + 1)
	KT1_CHECK_EQ(BrakeAllow(1.0f, 0.05f, 0.0f), 1.0f);
	KT1_CHECK_EQ(BrakeAllow(1.0f, 0.05f, -4.0f), 1.0f);
	KT1_CHECK(Near(BrakeAllow(1.0f, 0.05f, 10.0f), 1.4142f, 1e-3f));
}

KT1_CASE("MOVE-STEERCAP-CIRCLE", "a target off the travel direction caps the speed at share x turnRate x D / (2 sin phi); ahead or on top: none") {
	// dead ahead and on top: none
	KT1_CHECK_EQ(CircleCap(1.0f, 0.0f, 50.0f, 0.0f, 0.1f, 0.49f, 9.0f), 9.0f);
	KT1_CHECK_EQ(CircleCap(1.0f, 0.0f, 0.0f, 0.0f, 0.1f, 0.49f, 9.0f), 9.0f);
	// abeam at 20 elmos: 0.49 x 0.1 x 20 / 2 = 0.49, either side
	KT1_CHECK(Near(CircleCap(1.0f, 0.0f, 0.0f, 20.0f, 0.1f, 0.49f, 9.0f), 0.49f, 1e-5f));
	KT1_CHECK(Near(CircleCap(1.0f, 0.0f, 0.0f, -20.0f, 0.1f, 0.49f, 9.0f), 0.49f, 1e-5f));
	// 30 deg off at 20 elmos: sin = 0.5, cap = 0.98
	KT1_CHECK(Near(CircleCap(1.0f, 0.0f, 17.320508f, 10.0f, 0.1f, 0.49f, 9.0f), 0.98f, 1e-4f));
}

KT1_CASE("MOVE-STEERCAP-TURN", "the travel heading turns at max(def rate, speed / turnRadius) a frame and wraps; no snap to the way") {
	// no radius: the def's rate; a fast small-radius unit: the radius term
	KT1_CHECK_EQ(TravelTurnLimit(100.0f, 3.0f, 0.0f, 10430.378f), 100.0f);
	KT1_CHECK(Near(TravelTurnLimit(100.0f, 3.0f, 30.0f, 10430.378f), 1043.0378f, 1e-2f));
	KT1_CHECK_EQ(TravelTurnLimit(100.0f, 0.1f, 30.0f, 10430.378f), 100.0f);
	// a half turn wanted: one frame moves only the limit
	KT1_CHECK_EQ(int(TurnHeadingToward(short(0), short(-32768), 300)), -300);
	KT1_CHECK_EQ(int(TurnHeadingToward(short(1000), short(1100), 300)), 1100);
	KT1_CHECK_EQ(int(TurnHeadingToward(short(1000), short(-1000), 300)), 700);
	// across the wrap: 32600 toward -32600 (336 units the short way) turns up through 32767
	KT1_CHECK_EQ(int(TurnHeadingToward(short(32600), short(-32600), 300)), -32636);
	// repeated steps reach the way after ceil(delta / limit) frames
	short h = 0;
	int frames = 0;
	while (h != short(16384) && frames < 100) { h = TurnHeadingToward(h, short(16384), 1000); frames++; }
	KT1_CHECK_EQ(frames, 17);
}
