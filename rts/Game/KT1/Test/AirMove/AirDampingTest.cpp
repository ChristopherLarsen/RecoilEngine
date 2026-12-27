/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core cases of the air movement damping factor (MOV-012 v7): by hand from the original's
// CalcAirMovementDampingFactor.
#include "Game/KT1/Core/AirMove/AirDamping.h"
#include "Game/KT1/Core/AirMove/HoverBank.h"
#include "Game/KT1/Core/AirMove/IdleLanding.h"
#include "Game/KT1/Core/AirMove/WingedTakeoff.h"
#include "Game/KT1/Core/AirMove/WingedApproach.h"
#include "Game/KT1/Core/AirAttack/AirAttackState.h"
#include "Game/KT1/Core/AirMove/PassThrough.h"
#include "Game/KT1/Core/AirMove/BreakOff.h"
#include "Game/KT1/Test/KT1Test.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace AM = KT1::Core::AirMove;

KT1_CASE("AIRMOVE-WINGED-LIFT", "MOV-013-A: rise from rest, one early peak and a taper to the cruise lane") {
	// SF-MOV-13: 12 map units at a nominal 6 per second. Observe every tenth
	// of a second, independent of the simulation step.
	for (const int fps: {10, 30}) {
		float phase = 0, h = 0, previous = 0;
		for (int tick = 1; tick <= 20; ++tick) {
			const float start = h;
			for (int i = 0; i < fps / 10; ++i)
				h += AM::WingedLift(phase, 12.0f, 6.0f / fps, fps);
			const float gain = h - start;
			if (tick == 1) KT1_CHECK_EQ(gain, 0.0f);
			if (tick >= 2 && tick <= 5) KT1_CHECK(gain > previous);
			if (tick == 5) KT1_CHECK(gain > 0.6f);
			if (tick >= 6) KT1_CHECK(gain > 0.0f && gain < previous);
			previous = gain;
		}
		KT1_CHECK(h > 11.999f && h < 12.001f);
	}
}

KT1_CASE("AIRMOVE-WINGED-CAP", "MOV-013-D: normal vertical speed resumes after lift-off") {
	float phase = 0;
	// One reference tick per sample, including the stationary one.
	for (int i = 0; i < 25; ++i) AM::WingedLift(phase, 25.0f, 1.0f, 10);
	KT1_CHECK(phase < 0.0f);
	KT1_CHECK_EQ(AM::WingedLift(phase, 25.0f, 0.4f, 10), 0.4f);
}

KT1_CASE("AIRMOVE-IDLE-POINT", "03-013 an idle hover can land after coasting beyond the stop point") {
	// t1_air_gun_x has one footprint of depth. Only an empty hover order stops steering back.
	constexpr float turnDistance = 2.9f * 8.0f;
	KT1_CHECK(AM::AtIdlePoint(false, true, 40.0f, turnDistance));
	KT1_CHECK(!AM::AtIdlePoint(false, false, 40.0f, turnDistance));
	KT1_CHECK(!AM::AtIdlePoint(true, true, 40.0f, turnDistance));
	KT1_CHECK(AM::AtIdlePoint(true, true, turnDistance, turnDistance));
	KT1_CHECK(AM::AtIdlePoint(false, false, 0.0f, turnDistance));
}

KT1_CASE("AIRMOVE-LANDING-VETO", "03-012 a landing veto cancels a descent before touchdown") {
	KT1_CHECK(AM::MayDescend(0, true, false));
	KT1_CHECK(!AM::MayDescend(0, false, false));
	KT1_CHECK(!AM::MayDescend(0, true, true));
	KT1_CHECK(!AM::MayDescend(-1, true, false));
}

KT1_CASE("AIRMOVE-IDLE-DECAY", "03-013 authored decay applies with or without a hold, missing decay uses rate descent") {
	using AM::IdleDescent;
	// t1_air_fight_a has decay only. t2_air_gun_a has a hold height without decay.
	KT1_CHECK(AM::DescentProfile(0.672f / 30.0f, 0.0f, 174.4f) == IdleDescent::Decay);
	KT1_CHECK(AM::DescentProfile(0.0f, 33.6f, 160.0f) == IdleDescent::Rate);
	KT1_CHECK(AM::DescentProfile(0.0f, 0.0f, 80.0f) == IdleDescent::Rate);
	// MOV-015-G/M and E fixtures start at 12 MU, with a hold at 4 MU only in E.
	KT1_CHECK(AM::DescentProfile(2.0f / 30.0f, 0.0f, 96.0f) == IdleDescent::Decay);
	KT1_CHECK(AM::DescentProfile(2.0f / 30.0f, 32.0f, 96.0f) == IdleDescent::Hold);
	KT1_CHECK(AM::DescentProfile(2.0f / 30.0f, 32.0f, 32.0f) == IdleDescent::Decay);
}

KT1_CASE("AIRMOVE-TOUCHDOWN", "03-013 a landing spot occupied during descent must clear before touchdown") {
	using AM::Touchdown;
	int checks = 0;
	bool free = false;
	const auto clear = [&] { ++checks; return free; };
	KT1_CHECK(AM::CheckTouchdown(false, 0.8f, 0.8f, clear) == Touchdown::Airborne);
	KT1_CHECK(AM::CheckTouchdown(true, 0.0f, 0.8f, clear) == Touchdown::Airborne);
	KT1_CHECK_EQ(checks, 0);
	KT1_CHECK(AM::CheckTouchdown(false, 0.7f, 0.8f, clear) == Touchdown::Retry);
	free = true;
	KT1_CHECK(AM::CheckTouchdown(false, 0.7f, 0.8f, clear) == Touchdown::Land);
	KT1_CHECK_EQ(checks, 2);
}

KT1_CASE("AIRMOVE-DS210-LANDING-SPOT", "DS-000210: over a taken spot an idle aircraft picks the nearest free one of the first ring that has any") {
	// footprint side 16 elmos: rings 32 elmos apart round (1000, 1000)
	int asked = 0;
	float x = 1000, z = 1000;
	KT1_CHECK(AM::FindLandingSpot(x, z, 1003, 990, 16, [&](float, float) { ++asked; return true; }));
	KT1_CHECK(x == 1000 && z == 968);
	KT1_CHECK(asked <= 8);

	// the first ring is full: the second one, on the side of the aircraft
	x = z = 1000;
	KT1_CHECK(AM::FindLandingSpot(x, z, 900, 1001, 16, [](float cx, float cz) {
		return cx < 960 || cx > 1040 || cz < 960 || cz > 1040;
	}));
	KT1_CHECK(x == 936 && z == 1000);

	// nowhere free: the search ends and the point stays
	asked = 0;
	x = z = 1000;
	KT1_CHECK(!AM::FindLandingSpot(x, z, 1000.5f, 1000.5f, 16, [&](float, float) { ++asked; return false; }));
	KT1_CHECK(x == 1000 && z == 1000);
	KT1_CHECK_EQ(asked, 960);   // 15 whole rings: 4 x 15 x 16 spots
	KT1_CHECK(!AM::FindLandingSpot(x, z, 0, 0, 0, [](float, float) { return true; }));

	// a spot another aircraft is lowering onto is taken; side by side is not
	KT1_CHECK(AM::SpotsOverlap(1000, 1000, 8, 8, 1015, 990, 8, 8));
	KT1_CHECK(!AM::SpotsOverlap(1000, 1000, 8, 8, 1016, 1000, 8, 8));
}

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

KT1_CASE("AIR-RULE-GOAL", "RR-12: an idle drone flies to the goal its station keeps for it, and holds still with none") {
	KT1_CHECK(AM::HoldsStill(true, false, true, false));
	KT1_CHECK(!AM::HoldsStill(true, false, true, true));     // called back to its station
	KT1_CHECK(!AM::HoldsStill(true, true, true, false));     // its landing spot
	KT1_CHECK(!AM::HoldsStill(true, false, false, false));   // the waypoint step
	KT1_CHECK(!AM::HoldsStill(false, false, true, false));
}

KT1_CASE("AIR-PATROL-PASS-THROUGH", "a winged plane reaches a queued point within a second of top speed (L20208 air)") {
	using namespace KT1::Core::AirMove;
	// DESIGN: the L20208 scout passed B at 41.45 elmos flying about 150 elmos a second; base tolerance 4
	KT1_CHECK(PassedPoint(41.45f, 4.0f, true, true, 150.0f));
	KT1_CHECK(!PassedPoint(41.45f, 4.0f, false, true, 150.0f));        // a final goal keeps 4
	KT1_CHECK(!PassedPoint(41.45f, 4.0f, true, false, 150.0f));        // hovering: a quarter, 37.5
	KT1_CHECK(PassedPoint(37.0f, 4.0f, true, false, 150.0f));
	KT1_CHECK(PassedPoint(3.0f, 4.0f, false, true, 0.0f));
	KT1_CHECK(!PassedPoint(151.0f, 4.0f, true, true, 150.0f));
}

KT1_CASE("AIR-DS34-LEGACY-BREAK-OFF", "DS-000034: per-aircraft break-off from the legacy elmo keys, FAF bomber mults") {
	// t2_air_fb_a: air_break_off_trigger 80 elmos, supcom_air_pass_swing 40 elmos -> 10 / 5 map units
	const float trig = AM::ResolveBreakOff(AM::BREAK_OFF_UNSET, 80.0f, 19.6f, 8.0f);
	const float dist = AM::ResolveBreakOff(AM::BREAK_OFF_UNSET, 40.0f, 31.4f, 8.0f);
	KT1_CHECK_EQ(trig, 10.0f);
	KT1_CHECK_EQ(dist, 5.0f);
	KT1_CHECK_EQ(trig * AM::BOMBER_TRIGGER_MULT, 20.0f);   // FAF DEA0202 bomb run
	KT1_CHECK_EQ(dist * AM::BOMBER_DISTANCE_MULT, 40.0f);
	// control: an explicit map-unit key wins; no key at all keeps the role default
	KT1_CHECK_EQ(AM::ResolveBreakOff(14.7f, 80.0f, 19.6f, 8.0f), 14.7f);
	KT1_CHECK_EQ(AM::ResolveBreakOff(AM::BREAK_OFF_UNSET, AM::BREAK_OFF_UNSET, 9.8f, 8.0f), 9.8f);
}

KT1_RATE_CASE("AIRMOVE-LANDING-SPEED", "MOV-PAR M-1: a winged aircraft slows onto its idle point in the same time at both rates") {
	const int sps = testCase.StepsPerSecond();
	const float perStep = 1.0f / sps;
	const auto left = [&](float dist, float speed, float top, bool toSpot, float seconds) {   // elmos, elmos a second
		float step = speed * perStep;
		for (int i = 0; i < static_cast<int>(seconds * sps + 0.5f); ++i) {
			step = AM::LandingSpeed(step, top * perStep, dist, toSpot, sps);
			dist -= step;
		}
		return dist;
	};
	const auto near = [](float a, float b, float by) { return a - b < by && b - a < by; };
	// braked by the way left: 0.95 of it stays in each 30th of a second
	KT1_CHECK(near(left(20, 90, 90, false, 1.0f), 20 * 0.2146388f, 0.001f));
	KT1_CHECK(near(left(20, 90, 90, true, 2.0f), 20 * 0.0460698f, 0.001f));
	// far from the point its own speed dies away: 54 to 57 elmos in all
	const float coasted = 1000 - left(1000, 90, 90, false, 10.0f);
	KT1_CHECK(coasted > 53.5f && coasted < 57.5f);
	// onto a chosen spot it is never stuck at rest: a tenth of its top speed
	KT1_CHECK(near(1000 - left(1000, 0, 90, true, 1.0f), 9, 0.001f));
}

KT1_CASE("AIRMOVE-WINGED-APPROACH", "MO3, MO8d: a winged aircraft wants no more than the way left a second, less with its nose off, and is flown straight onto the point at the end") {
	// UEA0101: 19 map units a second, StartTurnDistance 5; 8 elmos a map unit, 30 steps a second
	const auto aim = [](float dist, float align, bool through) { return AM::ApproachPoint(dist, 152.0f / 30, align, through, 40.0f, 1, 1, false, 30); };
	const auto near = [](float a, float b) { return std::fabs(a - b) < 0.001f; };
	KT1_CHECK(near(aim(400, 1, false).speed * 30, 152));
	KT1_CHECK(near(aim(100, 1, false).speed * 30, 100));    // the way left
	KT1_CHECK(near(aim(100, 0.8f, false).speed * 30, 80));  // times how well the nose points there
	KT1_CHECK(near(aim(100, -1, false).speed * 30, 50));    // a half at least
	KT1_CHECK(!aim(41, -1, false).straight);
	KT1_CHECK(aim(39, -1, false).straight && near(aim(39, -1, false).speed * 30, 39));
	KT1_CHECK(!aim(10, 1, true).straight && near(aim(10, 1, true).speed * 30, 152));   // a further point follows: no slowing
}

KT1_RATE_CASE("AIRMOVE-LEVEL-GAIN", "MOV-012: in the air a T1 fighter and a T1 bomber gain speed as measured in the original, at both rates") {
	const int sps = testCase.StepsPerSecond();
	// KMove, top speed, the speed at the start, then 0.5, 1 and 2 s later (map units a second; the original, 2026-12-25)
	const float craft[][6] = {{1.5f, 15, 7.54f, 11.69f, 13.53f, 14.70f}, {1, 10, 4.14f, 6.54f, 7.96f, 9.29f}};
	for (const auto& c : craft) {
		const float rate = -std::log(1.0f - AM::LevelGainShare(c[0], false)) * 10.0f / sps;
		float speed = c[2];
		for (int i = 1; i <= 2 * sps; ++i) {
			speed = c[1] - (c[1] - speed) * std::exp(-rate);
			if (i * 2 == sps) KT1_CHECK(std::fabs(speed - c[3]) < 0.05f);
			if (i == sps) KT1_CHECK(std::fabs(speed - c[4]) < 0.05f);
		}
		KT1_CHECK(std::fabs(speed - c[5]) < 0.05f);
	}
}

KT1_RATE_CASE("AIRMOVE-DRONE-NEARS", "SP5b: a commander's drone (top 4, KMove 1, KMoveDamping 1.2) flies 10.7 map units to its spot in the original's 4.0 s, passes it by less than one and comes to rest") {
	const float sps = testCase.StepsPerSecond();
	float x = -10.7f * 8, v = 0, there = 0, past = 0;
	for (int i = 1; i <= 15 * testCase.StepsPerSecond(); ++i) {
		const auto aim = AM::ApproachPoint(std::fabs(x), 4 * 8 / sps, 1.0f, false, 0.0f, 1.0f, 1.2f, false, sps);
		const float want = (x < 0 ? 1.0f : -1.0f) * aim.speed;
		v = want + (v - want) * std::exp(-aim.rate);
		x += v;
		if (there == 0 && std::fabs(x) <= 2) there = i / sps;
		past = std::max(past, x);
	}
	KT1_CHECK(there > 3.6f && there < 4.2f);
	KT1_CHECK(past < 8 && std::fabs(x) < 0.5f);
}

KT1_RATE_CASE("AIRMOVE-WINGED-SETTLES", "MO3, MO8d: drawn straight onto it an aircraft comes to rest on a point inside its turning circle, from any side, at both rates") {
	const int sps = testCase.StepsPerSecond();
	// top speed and turn (elmos, radians a second), start-turn distance, damping cap: UEA0101, UEA0103, UEA0304, XSA0402
	const float craft[][4] = {{152, 0.8f, 40, 1}, {80, 1.5f, 11.2f, 2}, {136, 1.2f, 40, 2}, {144, 0.9f, 8, 2}};
	for (const auto& c : craft) {
		for (int side = 0; side < 8; ++side) {
			// it passes abeam of the point at top speed, the point well inside its turning circle
			float x = 60 * std::cos(side * 0.785398f), z = 60 * std::sin(side * 0.785398f), nose = 0, speed = c[0] / sps, vx = 0, vz = speed;
			const float rise = std::log(10.0f) / 3.8f / sps;
			for (int i = 0; i < 30 * sps; ++i) {
				const float dist = std::hypot(x, z), wx = -x / dist, wz = -z / dist;
				const auto a = AM::ApproachPoint(dist, c[0] / sps, std::sin(nose) * wx + std::cos(nose) * wz, false, c[2], 1, c[3], false, sps);
				if (a.straight) {
					const float keep = std::exp(-a.rate);
					vx = wx * a.speed + (vx - wx * a.speed) * keep;
					vz = wz * a.speed + (vz - wz * a.speed) * keep;
					speed = std::hypot(vx, vz);
				} else {
					const float off = std::remainder(std::atan2(wx, wz) - nose, 6.2831853f), most = c[1] / sps;
					nose += std::clamp(off, -most, most);
					speed = a.speed - (a.speed - speed) * std::exp(-(speed < a.speed ? rise : a.rate));
					vx = std::sin(nose) * speed;
					vz = std::cos(nose) * speed;
				}
				x += vx;
				z += vz;
			}
			KT1_CHECK(std::hypot(x, z) < c[2]);
			KT1_CHECK(speed * sps < 8);
		}
	}
}

KT1_RATE_CASE("AIRMOVE-NOSE-TO-POINT", "playtest bug 12: a plane held to a slow group's speed turns its nose to its point and does not fly there tail first") {
	const int sps = testCase.StepsPerSecond();
	// a scout (UEA0101) held to a tank's 27 elmos a second, its point 600 behind it: under StartTurnDistance a second it flies straight there
	float z = 0, nose = 3.1415927f, speed = 0, tailFirst = 0;
	for (int i = 0; i < 20 * sps; ++i) {
		const float dist = 600 - z;
		const auto a = AM::ApproachPoint(dist, 27.0f / sps, std::cos(nose), false, 40, 1, 1, false, sps);
		KT1_CHECK(a.straight);
		KT1_CHECK(AM::NoseToPoint(dist, 40));
		const float most = 0.8f / sps;
		if (AM::NoseToPoint(dist, 40)) nose += std::clamp(-nose, -most, most);
		speed = a.speed - (a.speed - speed) * std::exp(-a.rate);
		z += speed;
		if (std::cos(nose) < 0) tailFirst += 1.0f / sps;
	}
	KT1_CHECK(tailFirst < 2.1f);
	KT1_CHECK(std::fabs(nose) < 0.01f);
	KT1_CHECK(!AM::NoseToPoint(39, 40));
}

KT1_RATE_CASE("AIRMOVE-CIRCLE-FLIGHT", "MO8c: an armed transport goes round its target at the ring drawn and at about half its top speed, a gunship drifts") {
	const int sps = testCase.StepsPerSecond();
	// ring, ahead, top speed (map units), KMove; the speed the original's own steps come to
	const float craft[][5] = {{7.7f, 14.5f, 14.5f, 2, 7.4f}, {7.0f, 14.5f, 14.5f, 2, 6.6f}, {12, 3, 13.5f, 0.8f, 1.2f}};
	for (const auto& c : craft) {
		float x = c[0], z = 0, vx = 0, vz = 0, way = 0, far = 0;
		const int from = 30 * sps, to = 60 * sps;
		for (int i = 0; i < to; ++i) {
			const auto p = KT1::Core::AirAttack::RingPoint(x * 8, z * 8, c[0] * 8, 1, c[1] * 8);
			const float dx = p.x - x * 8, dz = p.z - z * 8, dist = std::hypot(dx, dz);
			const auto a = AM::ApproachPoint(dist, c[2] * 8 / sps, 1, false, 80, c[3], 2, false, sps);
			const float wx = dx / dist * a.speed, wz = dz / dist * a.speed, keep = std::exp(-a.rate);
			vx = wx + (vx - wx) * keep;
			vz = wz + (vz - wz) * keep;
			x += vx / 8;
			z += vz / 8;
			if (i < from) continue;
			way += std::hypot(vx, vz) / 8;
			far += std::hypot(x, z);
		}
		const float speed = way * sps / (to - from), ring = far / (to - from);
		KT1_CHECK(std::fabs(speed - c[4]) < 1.0f);
		KT1_CHECK(std::fabs(ring - c[0]) < 1.5f);
		if (std::fabs(speed - c[4]) >= 1.0f || std::fabs(ring - c[0]) >= 1.5f) std::printf("circle: ring %.2f speed %.2f\n", ring, speed);
	}
}
