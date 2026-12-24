/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Intel/IntelReasons.h, engine-free: 12-055 stun and the other reasons switch off radar, sonar and omni, not vision.

#include "../KT1Test.h"

#include "Game/KT1/Core/Intel/IntelReasons.h"
#include "Game/KT1/Core/Intel/IntelRecharge.h"

using namespace KT1::Core::IntelReasons;

KT1_CASE("INTEL-BUILD-GATE", "12-055/063 construction and stun independently gate active sensors") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	KT1_CHECK(Available(false, WHY_STUN, false, false, true));
	KT1_CHECK(!Available(false, WHY_NONE, false, false, false));
	KT1_CHECK(!Available(true, WHY_NONE, false, false, true));
	KT1_CHECK(!Available(true, WHY_STUN, true, false, true));
	KT1_CHECK(Available(true, WHY_NONE, true, false, true));
}

KT1_CASE("INTEL-WHY", "12-055 a stunned unit loses its switched sensors, keeps its vision, and returns when every reason clears") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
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
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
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
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	KT1_CHECK(!CarriedOff(true) && !CarriedOff(false));
	for (const bool switched : {false, true}) {
		KT1_CHECK(Available(switched, WHY_NONE, true, true, true));
		KT1_CHECK_EQ(Available(switched, WHY_NONE, false, true, true), !switched);
		KT1_CHECK_EQ(Available(switched, WHY_TOGGLE, true, true, true), !switched);   // its own switch still counts
		KT1_CHECK_EQ(Available(switched, Stored(true), true, true, true), !switched);  // carrier storage still stops it
	}
}

KT1_CASE("INTEL-STORED-CARGO", "DS-000013: an aircraft in carrier storage loses radar, sonar and omni, keeps vision, and gets them back on release") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	const uint8_t stored = uint8_t(Collect(false, false, false, false) | Stored(true));
	KT1_CHECK_EQ(int(stored), int(WHY_CARGO));
	KT1_CHECK(!Works(true, stored));                       // radar, sonar, omni
	KT1_CHECK(Works(false, stored));                       // vision, water vision
	KT1_CHECK(!Available(true, stored, true, false, true));
	KT1_CHECK(Available(false, stored, true, false, true));
	KT1_CHECK(Works(true, Collect(false, false, false, false) | Stored(false)));   // released
	KT1_CHECK_EQ(int(Shown(Collect(false, false, true, false) | Stored(true))), int(WHY_STUN));
}

using KT1::Core::Intel::Kind;
using KT1::Core::Intel::UnitWait;

KT1_CASE("INTEL-RECHARGE", "DS-000229: whatever switched intel off, it waits its whole time once the last reason clears") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	UnitWait u;
	const auto r = [&u](bool built, bool on, int now, int wait) { return u.Step(Kind::Sensors, built, on, now, wait); };
	const int wait = 60;   // PARITY:DS-000229 2 s ReactivateTime at 30 steps a second
	KT1_CHECK(r(true, true, 0, wait));                // never off: no wait
	KT1_CHECK(!r(true, false, 100, wait));            // the store runs empty
	KT1_CHECK(!r(true, true, 200, wait));             // energy is back: dark until 260
	KT1_CHECK(!r(true, true, 200, wait));             // asked again in the step: the same answer
	KT1_CHECK(!r(true, true, 259, wait));
	KT1_CHECK(!r(true, false, 259, wait));            // empty again: the wait is cancelled
	KT1_CHECK(!r(true, true, 270, wait));             // and starts anew, until 330
	KT1_CHECK(!r(true, true, 329, wait));
	KT1_CHECK(r(true, true, 330, wait));
	KT1_CHECK(u.off == 0 && u.Knows(Kind::Sensors) && u.waiting == 0 && u.until == UnitWait::IDLE);
	KT1_CHECK(!r(true, false, 400, 0) && r(true, true, 401, 0));   // an explicit 0: on at once
}

KT1_CASE("INTEL-RECHARGE-BUILT", "DS-000229: finishing construction turns intel on at once; an upgrade's intel, off until installed, waits") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	UnitWait r;
	KT1_CHECK(!r.Step(Kind::Fields, false, true, 0, 60) && !r.Step(Kind::Fields, false, false, 10, 60));
	KT1_CHECK(!r.Knows(Kind::Fields));
	KT1_CHECK(r.Step(Kind::Fields, true, true, 20, 60));
	UnitWait upgrade;
	KT1_CHECK(!upgrade.Step(Kind::Stealth, true, false, 0, 60) && !upgrade.Step(Kind::Stealth, true, true, 30, 60) && upgrade.Step(Kind::Stealth, true, true, 90, 60));
}

// PARITY:IN5 lua.nx2 lua/defaultcomponents.lua:87, 213-246, 249-272
KT1_CASE("INTEL-ONE-WAIT", "IN5: a unit has one wait: a kind that goes off stops it for all, and they work again after a later wait") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	constexpr int WAIT = 30;
	UnitWait u;
	const auto ask = [&u](Kind k, bool on, int now) { return u.Step(k, true, on, now, WAIT); };
	KT1_CHECK(ask(Kind::Stealth, true, 0) && ask(Kind::ShoreSonar, true, 0) && ask(Kind::Jammer, true, 0));
	for (const Kind k : {Kind::Stealth, Kind::ShoreSonar}) KT1_CHECK(!ask(k, false, 100));   // the store is empty
	for (const Kind k : {Kind::Stealth, Kind::ShoreSonar}) KT1_CHECK(!ask(k, true, 200));    // energy: dark until 230
	KT1_CHECK(!ask(Kind::ShoreSonar, false, 215));                      // it walks ashore: the stealth's wait stops too
	KT1_CHECK(!ask(Kind::Stealth, true, 230) && !ask(Kind::Stealth, true, 5000));
	KT1_CHECK(ask(Kind::Jammer, true, 5000));                           // a kind that never went off works on
	KT1_CHECK(!ask(Kind::ShoreSonar, true, 6000));                      // back in the water: a new wait, for both
	KT1_CHECK(!ask(Kind::Stealth, true, 6029) && ask(Kind::Stealth, true, 6030) && ask(Kind::ShoreSonar, true, 6030));
}

KT1_CASE("INTEL-ONE-WAIT-JOIN", "IN5: a kind that comes back during a wait ends with it; one that is off at its end stays off") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	constexpr int WAIT = 30;
	UnitWait u;
	const auto ask = [&u](Kind k, bool on, int now) { return u.Step(k, true, on, now, WAIT); };
	for (const Kind k : {Kind::Cloak, Kind::Fields, Kind::Stealth}) KT1_CHECK(!ask(k, false, 0));
	KT1_CHECK(!ask(Kind::Cloak, true, 100) && !ask(Kind::Fields, true, 120));
	KT1_CHECK(ask(Kind::Fields, true, 130) && ask(Kind::Cloak, true, 130) && !ask(Kind::Stealth, false, 130));
	// two at one event, seen in either order and up to a round apart: the one that goes off does not stop the wait the other starts
	KT1_CHECK(!ask(Kind::Stealth, true, 200) && !ask(Kind::Cloak, false, 200) && ask(Kind::Stealth, true, 230));
	KT1_CHECK(!ask(Kind::Cloak, true, 240) && !ask(Kind::Stealth, false, 240 + KT1::Core::Rate::Steps(UnitWait::ROUND_S)) && ask(Kind::Cloak, true, 270));
	KT1_CHECK(!ask(Kind::Cloak, false, 280) && !ask(Kind::Stealth, true, 280) && ask(Kind::Stealth, true, 310));
	KT1_CHECK(!ask(Kind::Cloak, true, 320) && !ask(Kind::Stealth, false, 321 + KT1::Core::Rate::Steps(UnitWait::ROUND_S)) && !ask(Kind::Cloak, true, 900));   // later: it stops
	KT1_CHECK(!ask(Kind::Cloak, false, 901) && !ask(Kind::Stealth, true, 910) && ask(Kind::Stealth, true, 940));
	KT1_CHECK(!ask(Kind::Stealth, false, 1000) && !ask(Kind::Cloak, true, 1000) && ask(Kind::Cloak, true, 1030));
	KT1_CHECK(!u.Step(Kind::Stealth, false, true, 1040, WAIT) && !u.Knows(Kind::Stealth));
}

KT1_CASE("INTEL-ONE-WAIT-SEEN", "IN5: a kind that worked is remembered, so switching it off and on waits; one first seen off stops no wait") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	constexpr int WAIT = 30;
	UnitWait u;
	KT1_CHECK(!u.Knows(Kind::Stealth) && u.Step(Kind::Stealth, true, true, 0, WAIT) && u.Knows(Kind::Stealth));   // an upgrade's stealth
	KT1_CHECK(!u.Step(Kind::Stealth, true, false, 50, WAIT) && u.Knows(Kind::Stealth));
	KT1_CHECK(!u.Step(Kind::Stealth, true, true, 60, WAIT));
	KT1_CHECK(!u.Step(Kind::Cloak, true, false, 80, WAIT) && u.Step(Kind::Stealth, true, true, 90, WAIT));
}

KT1_RATE_CASE("INT-WAIT-ROUND-RATE", "RR-27: a kind seen off within 0.4 s of the wait's start does not stop it, a later one does") {
	const int sps = testCase.StepsPerSecond(), wait = 10 * sps, late = 2 * sps / 5;
	for (const bool after : {false, true}) {
		UnitWait w;
		w.Step(Kind::Stealth, true, true, 0, wait);     // works; the cloak is off
		w.Step(Kind::Cloak, true, false, 0, wait);
		KT1_CHECK(!w.Step(Kind::Cloak, true, true, sps, wait) && w.until == sps + wait);
		w.Step(Kind::Stealth, true, false, sps + late + (after ? 1 : 0), wait);
		KT1_CHECK_EQ(w.until == UnitWait::IDLE, after);
	}
}

KT1_CASE("INTEL-FREE-OMNI", "fa-lua DisableUnitIntel: an empty store leaves a maintenance-free omni on; every other reason switches it off") {
	const uint8_t starved = Collect(false, true, false, false);
	const uint8_t free = FreeOmni(false, false, false);
	KT1_CHECK(!Works(true, starved));                        // a paid omni (the omni sensor building), radar, sonar
	KT1_CHECK(Works(true, free));
	KT1_CHECK(!Works(true, FreeOmni(true, false, false)));   // its toggle
	KT1_CHECK(!Works(true, FreeOmni(false, false, true)));   // carrier storage
	KT1_CHECK(!Available(true, free, false, false, true));   // under construction
}

KT1_CASE("INTEL-FREE-OMNI-WAIT", "DS-000229: when the energy returns a paid sonar waits and the free omni never stops") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	using KT1::Core::Intel::Kind;
	UnitWait u;
	KT1_CHECK(u.Step(Kind::Sensors, true, true, 0, 60));
	KT1_CHECK(u.Step(Kind::FreeOmni, true, true, 0, 60));
	KT1_CHECK(!u.Step(Kind::Sensors, true, false, 300, 60));   // the store empties
	KT1_CHECK(u.Step(Kind::FreeOmni, true, true, 300, 60));
	KT1_CHECK(!u.Step(Kind::Sensors, true, true, 600, 60));    // energy back: the sonar recharges
	KT1_CHECK(u.Step(Kind::FreeOmni, true, true, 600, 60));
	KT1_CHECK(u.Step(Kind::Sensors, true, true, 660, 60));
	KT1_CHECK(u.Sound());
	UnitWait toggled;
	KT1_CHECK(toggled.Step(Kind::FreeOmni, true, true, 0, 60));
	KT1_CHECK(!toggled.Step(Kind::FreeOmni, true, false, 300, 60));
	KT1_CHECK(!toggled.Step(Kind::FreeOmni, true, true, 600, 60));   // switched back on, it recharges as any intel
	KT1_CHECK(toggled.Step(Kind::FreeOmni, true, true, 660, 60));
	KT1_CHECK(toggled.Sound());
}

