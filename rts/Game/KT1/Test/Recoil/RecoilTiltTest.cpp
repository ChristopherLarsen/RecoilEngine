/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Recoil/RecoilTilt.h, engine-free: the recoil impulse tilts the hull, it never pushes the unit (03-068).

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Core/Recoil/RecoilTilt.h"

using namespace KT1::Core::Recoil;

KT1_CASE("RECOIL-TILT", "an impulse exactly along the forward direction leaves the tilt at zero") {
	Tilt t;
	Add(t, 0.0f, 0.0f, 2.0f, 0.0f, 0.0f, 1.0f, 0.1f);
	KT1_CHECK_EQ(t.rx, 0.0f);
	KT1_CHECK_EQ(t.rz, 0.0f);
	KT1_CHECK_EQ(t.vx, 0.0f);
	KT1_CHECK_EQ(t.vz, 0.0f);
	Add(t, 0.0f, 0.0f, -3.0f, 0.0f, 0.0f, 1.0f, 0.1f);   // backwards along it is thrown away too
	KT1_CHECK_EQ(t.rx, 0.0f);
	KT1_CHECK_EQ(t.vz, 0.0f);
}

KT1_CASE("RECOIL-TILT-SIDE", "a sideways impulse of 1 with forward +z puts blend (0.1) on the recoil x, the tilt offset moves on Step") {
	Tilt t;
	Add(t, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.1f);
	KT1_CHECK_EQ(t.vx, 0.1f);
	KT1_CHECK_EQ(t.vz, 0.0f);
	KT1_CHECK_EQ(t.rx, 0.0f);   // Add feeds the recoil vector only; Step moves the tilt offset
	KT1_CHECK_EQ(t.rz, 0.0f);

	Tilt u;   // the forward part of a diagonal impulse is removed, the sideways part kept
	Add(u, 1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.1f);
	KT1_CHECK_EQ(u.vx, 0.1f);
	KT1_CHECK_EQ(u.vz, 0.0f);

	Step(t, 0.5f, 0.2f);   // damped first: tilt offset gets (1 - 0.5) * 0.1
	KT1_CHECK(std::fabs(t.rx - 0.5f * 0.1f) < 1e-6f);
	KT1_CHECK_EQ(t.rz, 0.0f);
}

KT1_CASE("RECOIL-TILT-SETTLE", "with no further impulse the wobble settles below 1e-4 within 200 steps") {
	Tilt t;
	Add(t, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.1f);
	for (int i = 0; i < 200; ++i)
		Step(t, 0.5f, 0.2f);
	const float tiltMag = std::sqrt(t.rx * t.rx + t.rz * t.rz);
	const float recoilMag = std::sqrt(t.vx * t.vx + t.vz * t.vz);
	KT1_CHECK(tiltMag < 1e-4f);
	KT1_CHECK(recoilMag < 1e-4f);
}

KT1_RATE_CASE("RECOIL-TILT-RATE", "the spring runs once per 0.1 s at any rate; between two ticks the shown tilt moves evenly, and only a hull at rest says so") {
	const int n = testCase.StepsPerSecond() / 10;
	Tilt ticks, t;
	KT1_CHECK(AtRest(t));
	Add(ticks, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, BLEND);
	Add(t, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, BLEND);
	for (int i = 1; i <= 10; ++i) {
		const float before = ticks.rx;
		Step(ticks, DAMPING, STABILITY);
		for (int k = 0; k < n; ++k) {
			StepFrame(t, i * n + k, true);
			KT1_CHECK(std::fabs(ShownTilt(t, i * n + k).rx - (before + (ticks.rx - before) * (k + 1) / n)) < 1e-6f);
		}
		KT1_CHECK(t.rx == ticks.rx && t.vx == ticks.vx && !AtRest(t));
	}
}

KT1_RATE_CASE("RECOIL-TILT-WATER", "on land a shot's recoil gathers but does not rock the hull; entering the water lets it out in one step, and on the water the spring runs") {
	const int n = testCase.StepsPerSecond() / 10;
	Tilt t, one;
	Add(t, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, BLEND);
	for (int f = 0; f < 10 * n; ++f) {
		StepFrame(t, f, false);
		KT1_CHECK(t.rx == 0.0f && t.vx == BLEND && ShownTilt(t, f).rx == 0.0f);
	}
	Add(one, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, BLEND);
	Step(one, DAMPING, STABILITY);
	EnterWater(t);
	KT1_CHECK(t.rx == one.rx && t.vx == one.vx && one.rx != 0.0f);
	for (int f = 10 * n; f < 20 * n; ++f) StepFrame(t, f, false);      // the transition: held, and shown so
	KT1_CHECK(t.rx == one.rx && t.vx == one.vx && ShownTilt(t, 19 * n).rx == one.rx);
	for (int f = 20 * n; f < 220 * n; ++f) StepFrame(t, f, true);
	KT1_CHECK(std::fabs(t.rx) < 1e-4f);
}
