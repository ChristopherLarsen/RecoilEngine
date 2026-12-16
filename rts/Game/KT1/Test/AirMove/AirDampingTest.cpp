/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core cases of the air movement damping factor (MOV-012 v7): by hand from the original's
// CalcAirMovementDampingFactor.
#include "Game/KT1/Core/AirMove/AirDamping.h"
#include "Game/KT1/Core/AirMove/HoverBank.h"
#include "Game/KT1/Test/KT1Test.h"

namespace AM = KT1::Core::AirMove;

KT1_CASE("AIRMOVE-HOVER-BANK", "a hovering aircraft can bank sideways without pitching, with less lean near the ground") {
	// t2_air_gun_x: a_pfwd=0, cruise altitude 80 elmos, bank factor 0.1 and gravity 39.2 elmos/s².
	const bool pitch = AM::BankForward("a_loco=rotor;a_pfwd=0;a_spin=0");
	KT1_CHECK(!pitch && AM::BankForward("a_loco=rotor;a_pfwd=1") && AM::BankForward(""));
	for (float fps : {10.0f, 30.0f}) {
		const float gravity = 39.2f / (fps * fps);
		const auto cruise = AM::HoverBank(gravity, -gravity, 0, 1, pitch, 0.1f, gravity, 80, 80);
		KT1_CHECK(cruise.x > 0.0999f && cruise.x < 0.1001f && cruise.z == 0);
		const auto low = AM::HoverBank(gravity, -gravity, 0, 1, pitch, 0.1f, gravity, 20, 80);
		KT1_CHECK(low.x == cruise.x * 0.25f && low.z == 0);
		const auto side = AM::HoverBank(gravity, -gravity, 1, 0, pitch, 0.1f, gravity, 100, 80);
		KT1_CHECK(side.x == 0 && side.z == -cruise.x);
		const auto both = AM::HoverBank(gravity, -gravity, 0, 1, true, 0.1f, gravity, 80, 80);
		KT1_CHECK(both.x == cruise.x && both.z == -cruise.x);
	}
}

KT1_CASE("AIRMOVE-HOVER-GUARDS", "no tilt on the ground, with no positive cruise height or gravity, or with the bank disabled") {
	KT1_CHECK(AM::HoverBank(1, 1, 0, 1, true, 0.1f, 1, 0, 80).x == 0);
	KT1_CHECK(AM::HoverBank(1, 1, 0, 1, true, 0.1f, 1, 80, 0).z == 0);
	KT1_CHECK(AM::HoverBank(1, 1, 0, 1, true, 0.1f, 0, 80, 80).x == 0);
	KT1_CHECK(AM::HoverBank(1, 1, 0, 1, true, 0, 1, 80, 80).z == 0);
}

KT1_CASE("AIRMOVE-DAMPING", "MOV-012 v7: KMove when the formation top speed is at or below the control length, else the ratio, capped at KMoveDamping; TARGETCHASER exactly 1") {
	// (a) 20 elmos/s wanted, top 15: the length is held to 15, so the top speed is not over it: KMove
	KT1_CHECK(AM::DampingFactor(20, 15, 1.05f, 2.1f, false) == 1.05f);
	// (b) 7.5 wanted of top 15: denominator 7.5, ratio 2.0 under KMoveDamping 2.1
	KT1_CHECK(AM::DampingFactor(7.5f, 15, 1.05f, 2.1f, false) == 2.0f);
	// (c) 3 wanted of top 15: ratio 5 capped at KMoveDamping 2.1; a target chaser is exactly 1
	KT1_CHECK(AM::DampingFactor(3, 15, 1.05f, 2.1f, false) == 2.1f);
	KT1_CHECK(AM::DampingFactor(3, 15, 1.05f, 2.1f, true) == 1.0f);
}

KT1_CASE("AIRMOVE-DAMPING-FLOOR", "MOV-012 v7: the control length's denominator floor is 1.05 elmos/s") {
	// 0.5 wanted of top 2.1: the denominator 1.05, ratio exactly 2.0
	KT1_CHECK(AM::DampingFactor(0.5f, 2.1f, 1.05f, 10.0f, false) == 2.0f);
	// top 1 is not over the floor: KMove
	KT1_CHECK(AM::DampingFactor(0.5f, 1.0f, 1.05f, 10.0f, false) == 1.05f);
}

KT1_CASE("AIRMOVE-DAMPING-LEN", "MOV-012 v7: the goal distance (elmos) is held to the formation top speed (elmos/s), and the factor follows the held length") {
	// 7.5 elmos out at a 15 elmos/s top speed (0.5 elmos/frame at GAME_SPEED 30): desired 7.5, factor 2.0
	const float topSpeed = 15.0f / 30.0f;
	const float formationTop = 30.0f * topSpeed;
	const float nearLen = AM::DesiredLen(7.5f, topSpeed, 30.0f);
	KT1_CHECK(nearLen == 7.5f);
	KT1_CHECK(AM::DampingFactor(nearLen, formationTop, 1.05f, 2.1f, false) == 2.0f);
	// far out: the length is the formation top speed, so the factor is KMove
	const float farLen = AM::DesiredLen(500.0f, topSpeed, 30.0f);
	KT1_CHECK(farLen == formationTop);
	KT1_CHECK(AM::DampingFactor(farLen, formationTop, 1.05f, 2.1f, false) == 1.05f);
}
