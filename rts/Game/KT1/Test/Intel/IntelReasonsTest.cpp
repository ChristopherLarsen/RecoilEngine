/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Intel/IntelReasons.h, engine-free: 12-055 stun and the other reasons switch off radar, sonar and omni, not vision.

#include "../KT1Test.h"

#include "Game/KT1/Core/Intel/IntelReasons.h"

using namespace KT1::Core::IntelReasons;

KT1_CASE("INTEL-BUILD-GATE", "12-055/063 construction, transport and stun independently gate active sensors") {
	KT1_CHECK(Available(false, WHY_STUN, false, false, true));
	KT1_CHECK(!Available(false, WHY_NONE, false, false, false));
	KT1_CHECK(!Available(false, WHY_NONE, true, true, true));
	KT1_CHECK(!Available(true, WHY_NONE, false, false, true));
	KT1_CHECK(!Available(true, WHY_STUN, true, false, true));
	KT1_CHECK(!Available(true, WHY_NONE, true, true, true));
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
