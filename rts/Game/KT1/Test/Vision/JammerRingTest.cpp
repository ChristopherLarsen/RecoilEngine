/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Vision JammerRing: the port of gfx_jammer_ring.lua's numbers (D09).

#include "../KT1Test.h"

#include "Game/KT1/Core/Vision/JammerRing.h"

using namespace KT1::Core::Vision;

KT1_CASE("JAMRING-RADIUS", "spc_jam_radius in map squares first, then the engine radius, else none (U.JamRadius)") {
	const JammerRingLook look;
	KT1_CHECK_EQ(JamRadius(40.0f, 500.0f, look), 320.0f);
	KT1_CHECK_EQ(JamRadius(0.0f, 500.0f, look), 500.0f);
	KT1_CHECK_EQ(JamRadius(-1.0f, 0.0f, look), 0.0f);
}

KT1_CASE("JAMRING-ALPHA", "the ring is 0.6 on and 0.25 off") {
	const JammerRingLook look;
	KT1_CHECK_EQ(RingAlpha(true, look), 0.6f);
	KT1_CHECK_EQ(RingAlpha(false, look), 0.25f);
}

KT1_CASE("JAMRING-PHASE", "the ripple runs out once every 2.5 s of drawn sim time and holds still on one frame") {
	const JammerRingLook look;
	KT1_CHECK_EQ(RipplePhase(0, 0.0f, 30.0f, look), 0.0f);
	KT1_CHECK(std::fabs(RipplePhase(37, 0.5f, 30.0f, look) - 0.5f) < 1e-6f);   // 37.5 steps of 75
	KT1_CHECK(std::fabs(RipplePhase(75 * 4 + 15, 0.0f, 30.0f, look) - 0.2f) < 1e-6f);
	KT1_CHECK_EQ(RipplePhase(123, 0.25f, 30.0f, look), RipplePhase(123, 0.25f, 30.0f, look));
	KT1_CHECK_EQ(RipplePhase(10, 0.0f, 0.0f, look), 0.0f);
}

KT1_CASE("JAMRING-RIPPLE", "the ripple grows to the ring and fades; none while off or with Reduce motion") {
	const JammerRingLook look;
	const Ripple r = RippleOf(400.0f, true, false, 0.25f, look);
	KT1_CHECK_EQ(r.radius, 100.0f);
	KT1_CHECK(std::fabs(r.alpha - 0.35f * 0.75f) < 1e-6f);
	KT1_CHECK_EQ(RippleOf(400.0f, false, false, 0.25f, look).alpha, 0.0f);
	KT1_CHECK_EQ(RippleOf(400.0f, true, true, 0.25f, look).alpha, 0.0f);
}
