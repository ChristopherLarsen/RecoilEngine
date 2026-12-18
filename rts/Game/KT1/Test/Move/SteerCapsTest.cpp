/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move SteerCaps: the path-corner and turn-circle caps and the travel turn step (recheck 03-100 #2, #3).

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Core/Move/SteerCaps.h"
#include "Game/KT1/Core/Move/Reverse.h"

using namespace KT1::Core::Move;

static bool Near(float a, float b, float tol) { return std::fabs(a - b) <= tol; }

KT1_CASE("MOVE-TRAFFIC-ON-GROUND", "03-019/020 only live ground traffic can trigger a crossing wait or side step") {
	KT1_CHECK(GroundTraffic(false, false, false, true));
	KT1_CHECK(!GroundTraffic(false, true, false, true));
	KT1_CHECK(!GroundTraffic(false, false, true, true));
	KT1_CHECK(!GroundTraffic(false, false, false, false));
	KT1_CHECK(!GroundTraffic(true, false, false, true));
}

KT1_CASE("MOVE-HEAD-ON-SIDE", "03-117 mixed widths choose opposite world sides when meeting head-on") {
	// Played t1_land_scout_x and t2_land_msl_z. At 1.25 elmos the wide mover alone used to call them in line.
	constexpr float narrow = 8.0f;
	constexpr float wide = 12.8f;
	KT1_CHECK_EQ(HeadOnSide(1.25f, narrow, wide), -1.0f);
	KT1_CHECK_EQ(HeadOnSide(1.25f, wide, narrow), -1.0f);
	KT1_CHECK_EQ(HeadOnSide(-1.25f, wide, narrow), 1.0f);
	KT1_CHECK_EQ(HeadOnSide(0.0f, wide, narrow), 1.0f);
	KT1_CHECK_EQ(HeadOnSide(0.9f, narrow, wide), 1.0f);
	KT1_CHECK_EQ(HeadOnSide(1.0f, wide, narrow), -1.0f);
	KT1_CHECK_EQ(HeadOnSide(1.25f, wide, wide), 1.0f);
}

KT1_CASE("MOVE-REVERSE-GOAL", "03-111 uses the authored distance and turns forward for distant open goals") {
	// Played t1_land_tank_a. The M4-A acceptance goal is four map units behind it.
	const float limit = BackUpDistance(-1.0f, 35.2f, 47.2f);
	KT1_CHECK_EQ(limit, 35.2f);
	KT1_CHECK_EQ(BackUpDistance(0.0f, 35.2f, 47.2f), 0.0f);
	KT1_CHECK_EQ(BackUpDistance(-1.0f, 0.0f, 47.2f), 47.2f);
	KT1_CHECK(SelectReverse(32.0f, -1.0f, limit, true, false) == ReverseChoice::Straight);
	KT1_CHECK(SelectReverse(limit, -0.51f, limit, true, false) == ReverseChoice::Straight);
	KT1_CHECK(SelectReverse(limit, -0.50f, limit, true, false) == ReverseChoice::Swing);
	KT1_CHECK(SelectReverse(36.0f, -1.0f, limit, true, false) == ReverseChoice::CheckClearance);
	KT1_CHECK(SelectReverse(96.0f, -1.0f, limit, true, false) == ReverseChoice::CheckClearance);
	KT1_CHECK(SelectReverse(32.0f, 1.0f, limit, true, false) == ReverseChoice::Forward);
	KT1_CHECK(SelectReverse(0.0f, -1.0f, limit, true, true) == ReverseChoice::Forward);
}

KT1_CASE("MOVE-REVERSE-START", "03-111 a blocked turn cannot bypass the speed gate, an ongoing swing can finish") {
	constexpr float top = 27.2f / 30.0f; // played t1_land_tank_a in elmos per frame
	KT1_CHECK(!ReverseMayStart(false, top, top));
	KT1_CHECK(!ReverseMayStart(false, top * 0.5f, top));
	KT1_CHECK(ReverseMayStart(false, top * 0.49f, top));
	KT1_CHECK(ReverseMayStart(true, top, top));
	KT1_CHECK(SelectReverse(32.0f, -1.0f, 35.2f, false, false) == ReverseChoice::Forward);
	KT1_CHECK(SelectReverse(96.0f, -1.0f, 35.2f, false, false) == ReverseChoice::Forward);
	KT1_CHECK(SelectReverse(96.0f, 0.15f, 35.2f, false, true) == ReverseChoice::Swing);
	KT1_CHECK(SelectReverse(96.0f, 0.16f, 35.2f, true, true) == ReverseChoice::CheckClearance);
	KT1_CHECK(SelectReverse(96.0f, 0.87f, 35.2f, true, true) == ReverseChoice::Forward);
}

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

KT1_CASE("MOVE-IDLE-SEPARATE", "F1 crowding (FAF P5): two idle overlapping units are pushed apart; an idle unit still holds against a mover") {
	// before the fix an idle unit always held: both idle and overlapping, neither took a push (0.605 elmos apart for 10 s in KT1)
	KT1_CHECK(!HoldsInPair(true, true, true, true));
	KT1_CHECK(HoldsInPair(true, false, true, true));     // idle against a mover: holds (SupComGoRound kept)
	KT1_CHECK(!HoldsInPair(false, true, true, true));    // the mover never holds
	KT1_CHECK(HoldsInPair(true, true, false, true));     // a near miss of two idle units: no separation drift
	KT1_CHECK(HoldsInPair(true, true, true, false));     // switch off: the old rule
}
