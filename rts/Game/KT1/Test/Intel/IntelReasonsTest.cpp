/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Intel/IntelReasons.h, engine-free: 12-055 stun and the other reasons switch off radar, sonar and omni, not vision.

#include "../KT1Test.h"

#include "Game/KT1/Core/Intel/IntelReasons.h"
#include "Game/KT1/Core/Intel/IntelRecharge.h"

using namespace KT1::Core::IntelReasons;

KT1_CASE("INTEL-BUILD-GATE", "12-055/063 construction and stun independently gate active sensors") {
	KT1_CHECK(Available(false, WHY_STUN, false, false, true));
	KT1_CHECK(!Available(false, WHY_NONE, false, false, false));
	KT1_CHECK(!Available(true, WHY_NONE, false, false, true));
	KT1_CHECK(!Available(true, WHY_STUN, true, false, true));
	KT1_CHECK(Available(true, WHY_NONE, true, false, true));
}

KT1_CASE("INTEL-WHY", "12-055 a stunned unit loses its switched sensors, keeps its vision, and returns when every reason clears") {
	const uint8_t stun = Collect(false, false, true, false);
	KT1_CHECK_EQ(int(stun), int(WHY_STUN));
	KT1_CHECK(!Works(true, stun));                         // radar, sonar, omni
	KT1_CHECK(Works(false, stun));                         // vision, water vision
	const uint8_t two = Collect(true, false, true, false);
	KT1_CHECK(!Works(true, two));
	KT1_CHECK_EQ(int(Shown(two)), int(WHY_TOGGLE));        // the lowest reason is the one named
	KT1_CHECK(!Works(true, Collect(false, false, false, true)));   // the reactivation hold
	KT1_CHECK(!Works(true, Collect(false, true, false, false)));   // an upgrade swap
	KT1_CHECK(Works(true, Collect(false, false, false, false)));   // all clear
	KT1_CHECK_EQ(int(Shown(WHY_NONE)), int(WHY_NONE));
}

KT1_CASE("INTEL-STUN-PARITY", "intel-stun-check: as the original, stun never switches off radar, sonar, omni, jamming or false blips") {
	KT1_CHECK(!kStunGatesIntel);
	KT1_CHECK(!StunOff(true));
	KT1_CHECK(!StunOff(false));
	const uint8_t why = Collect(false, false, StunOff(true), false);
	KT1_CHECK_EQ(int(why), int(WHY_NONE));
	KT1_CHECK(Works(true, why));
	KT1_CHECK(Available(true, why, true, false, true));
}

// PARITY:fa-lua Unit.lua:4915 OnAttachedToTransport touches weapons and the bubble shield only; faf-re Entity::AdvanceCoords
KT1_CASE("INTEL-CARRIED-CARGO", "a unit riding on a transport or a pad keeps its vision, radar, sonar, omni and fields; an unfinished one has vision only") {
	KT1_CHECK(!CarriedOff(true) && !CarriedOff(false));
	for (const bool switched : {false, true}) {
		KT1_CHECK(Available(switched, WHY_NONE, true, true, true));
		KT1_CHECK_EQ(Available(switched, WHY_NONE, false, true, true), !switched);
		KT1_CHECK_EQ(Available(switched, WHY_TOGGLE, true, true, true), !switched);   // its own switch still counts
		KT1_CHECK_EQ(Available(switched, Stored(true), true, true, true), !switched);  // carrier storage still stops it
	}
}

KT1_CASE("INTEL-STORED-CARGO", "DS-000013: an aircraft in carrier storage loses radar, sonar and omni, keeps vision, and gets them back on release") {
	const uint8_t stored = uint8_t(Collect(false, false, false, false) | Stored(true));
	KT1_CHECK_EQ(int(stored), int(WHY_CARGO));
	KT1_CHECK(!Works(true, stored));                       // radar, sonar, omni
	KT1_CHECK(Works(false, stored));                       // vision, water vision
	KT1_CHECK(!Available(true, stored, true, false, true));
	KT1_CHECK(Available(false, stored, true, false, true));
	KT1_CHECK(Works(true, Collect(false, false, false, false) | Stored(false)));   // released
	KT1_CHECK_EQ(int(Shown(Collect(false, false, true, false) | Stored(true))), int(WHY_STUN));
}

KT1_CASE("INTEL-RECHARGE", "DS-000229: whatever switched intel off, it waits its whole time once the last reason clears") {
	KT1::Core::Intel::Recharge r;
	const int wait = 60;   // PARITY:DS-000229 2 s ReactivateTime at 30 steps a second
	KT1_CHECK(r.Step(true, true, 0, wait));                // never off: no wait
	KT1_CHECK(!r.Step(true, false, 100, wait));            // the store runs empty
	KT1_CHECK(!r.Step(true, true, 200, wait));             // energy is back: dark until 260
	KT1_CHECK(!r.Step(true, true, 259, wait));
	KT1_CHECK(!r.Step(true, false, 259, wait));            // empty again: the wait is cancelled
	KT1_CHECK(!r.Step(true, true, 270, wait));             // and starts anew, until 330
	KT1_CHECK(!r.Step(true, true, 329, wait));
	KT1_CHECK(r.Step(true, true, 330, wait));
	KT1_CHECK(!r.Step(true, false, 400, 0) && r.Step(true, true, 401, 0));   // an explicit 0: on at once
}

KT1_CASE("INTEL-RECHARGE-BUILT", "DS-000229: finishing construction turns intel on at once; an upgrade's intel, off until installed, waits") {
	KT1::Core::Intel::Recharge r;
	KT1_CHECK(!r.Step(false, true, 0, 60) && !r.Step(false, false, 10, 60));
	KT1_CHECK(r.Plain());
	KT1_CHECK(r.Step(true, true, 20, 60));
	KT1::Core::Intel::Recharge upgrade;
	KT1_CHECK(!upgrade.Step(true, false, 0, 60) && !upgrade.Step(true, true, 30, 60) && upgrade.Step(true, true, 90, 60));
}
