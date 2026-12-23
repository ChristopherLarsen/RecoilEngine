/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move/HoverLean.h, engine-free: the hover lean banks with acceleration, the wobble drifts slowly (03-064).

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Core/Move/HoverLean.h"

using namespace KT1::Core::Move::HoverLean;

KT1_CASE("HOVER-LEAN", "slope 0.525 over maxAccel 10.5 with dv (2,-1): tilt (0.1995,-0.09975) after one step, tiltX 0.3611 after a second identical step; the state is x/z only, there is no y") {
	State s;
	Step(s, 2.0f, -1.0f, 1, 0.525f, 10.5f, 0.0f, 0.0f);
	KT1_CHECK(std::fabs(s.tiltX - 0.1995f) < 1e-4f);
	KT1_CHECK(std::fabs(s.tiltZ + 0.09975f) < 1e-4f);
	Step(s, 2.0f, -1.0f, 2, 0.525f, 10.5f, 0.0f, 0.0f);
	KT1_CHECK(std::fabs(s.tiltX - 0.3611f) < 1e-4f);
}

KT1_RATE_CASE("HOVER-LEAN-FRAME", "the same acceleration gives the reference tick's tilt after 0.1 s at any rate, and a steady speed lets it go by the tick") {
	// t1_eng_y at maximum acceleration: 3.8 map units/s^2, so the reference tick gains 0.38 map units/s.
	State reference;
	Step(reference, 0.38f, -0.19f, 1, 0.5f, 3.8f, 0.0f, 0.0f);
	KT1_CHECK(std::fabs(reference.tiltX - 0.09975f) < 1e-6f);
	const int sps = testCase.StepsPerSecond(), n = sps / 10;
	const float accel = 3.8f * 8 / static_cast<float>(sps * sps);
	State s;
	for (int f = 1; f <= n; ++f) StepFrame(s, accel * f, -accel / 2 * f, f, 0.5f, accel, 0.0f, 0.0f);
	KT1_CHECK(std::fabs(s.tiltX - reference.tiltX) < 1e-6f && std::fabs(s.tiltZ - reference.tiltZ) < 1e-6f);
	for (int f = n + 1; f <= 2 * n; ++f) StepFrame(s, accel * n, -accel / 2 * n, f, 0.5f, accel, 0.0f, 0.0f);
	KT1_CHECK(std::fabs(s.tiltX - reference.tiltX * TILT_RETAIN) < 1e-6f);
}

KT1_RATE_CASE("HOVER-LEAN-TICKS", "two seconds of wobble are the original's twenty ticks bit for bit at any rate; between two ticks the shown lean moves evenly") {
	const int n = testCase.StepsPerSecond() / 10;
	State ticks, s;
	ticks.rng = s.rng = 4242u;
	for (int t = 1; t <= 20; ++t) {
		const float before = ticks.tiltX + ticks.wobOffX;
		Step(ticks, 0.0f, 0.0f, t, 0.0f, 0.0f, 0.1f, 0.01f);
		const float after = ticks.tiltX + ticks.wobOffX;
		for (int k = 0; k < n; ++k) {
			const int f = t * n + k;
			StepFrame(s, 0.0f, 0.0f, f, 0.0f, 0.0f, 0.1f, 0.01f);
			KT1_CHECK(std::fabs(LeanX(s, f) - (before + (after - before) * (k + 1) / n)) < 1e-6f);
		}
		KT1_CHECK_EQ(LeanX(s, t * n + n - 1), after);
		KT1_CHECK(s.wobOffX == ticks.wobOffX && s.wobOffZ == ticks.wobOffZ && s.wobVelX == ticks.wobVelX && s.rng == ticks.rng);
	}
	KT1_CHECK(s.wobOffX != 0.0f);
}

KT1_CASE("HOVER-LEAN-WOBBLE", "factor 0.1, speed 0.01: no re-roll on tick 1, re-roll on tick 6 inside [-0.1, 0.1]; over 120 steps the velocity stays within the speed and moves by at most the capped acceleration each step, everything finite") {
	State s;
	s.rng = 12345u;
	for (int tick = 1; tick <= 120; ++tick) {
		const float pvx = s.wobVelX, pvz = s.wobVelZ;
		Step(s, 0.0f, 0.0f, tick, 0.0f, 0.0f, 0.1f, 0.01f);
		if (tick == 1) {
			KT1_CHECK_EQ(s.wobTgtX, 0.0f);
			KT1_CHECK_EQ(s.wobTgtZ, 0.0f);
		}
		if (tick == 6) {
			KT1_CHECK(std::fabs(s.wobTgtX) <= 0.1f + 1e-6f);
			KT1_CHECK(std::fabs(s.wobTgtZ) <= 0.1f + 1e-6f);
			KT1_CHECK(s.wobTgtX != 0.0f || s.wobTgtZ != 0.0f);
		}
		const float dvx = s.wobVelX - pvx, dvz = s.wobVelZ - pvz;
		KT1_CHECK(std::sqrt(s.wobVelX * s.wobVelX + s.wobVelZ * s.wobVelZ) <= 0.01f + 1e-6f);
		KT1_CHECK(std::sqrt(dvx * dvx + dvz * dvz) <= 0.104f * 0.01f + 1e-6f);
		KT1_CHECK(std::isfinite(s.wobVelX) && std::isfinite(s.wobVelZ));
		KT1_CHECK(std::isfinite(s.wobOffX) && std::isfinite(s.wobOffZ));
	}
}

KT1_CASE("HOVER-LEAN-GUARDS", "maxAccel 0 or slope 0 keeps the tilt at zero; speed 0 keeps the wobble at zero despite a factor, factor 0 keeps its target at zero; two same-seed states fed identical steps match exactly after 60 steps") {
	State a;
	for (int tick = 1; tick <= 30; ++tick)
		Step(a, 2.0f, -1.0f, tick, 0.525f, 0.0f, 0.0f, 0.0f);
	KT1_CHECK_EQ(a.tiltX, 0.0f);
	KT1_CHECK_EQ(a.tiltZ, 0.0f);

	State b;
	for (int tick = 1; tick <= 30; ++tick)
		Step(b, 2.0f, -1.0f, tick, 0.0f, 10.5f, 0.0f, 0.0f);
	KT1_CHECK_EQ(b.tiltX, 0.0f);
	KT1_CHECK_EQ(b.tiltZ, 0.0f);

	State c;
	c.rng = 999u;
	for (int tick = 1; tick <= 60; ++tick)
		Step(c, 0.0f, 0.0f, tick, 0.0f, 0.0f, 0.1f, 0.0f);
	KT1_CHECK_EQ(c.wobVelX, 0.0f);
	KT1_CHECK_EQ(c.wobVelZ, 0.0f);
	KT1_CHECK_EQ(c.wobOffX, 0.0f);
	KT1_CHECK_EQ(c.wobOffZ, 0.0f);

	State d;
	d.rng = 999u;
	for (int tick = 1; tick <= 60; ++tick)
		Step(d, 0.0f, 0.0f, tick, 0.0f, 0.0f, 0.0f, 0.01f);
	KT1_CHECK_EQ(d.wobTgtX, 0.0f);
	KT1_CHECK_EQ(d.wobTgtZ, 0.0f);
	KT1_CHECK_EQ(d.wobVelX, 0.0f);
	KT1_CHECK_EQ(d.wobVelZ, 0.0f);
	KT1_CHECK_EQ(d.wobOffX, 0.0f);
	KT1_CHECK_EQ(d.wobOffZ, 0.0f);

	State e, f;
	e.rng = 777u;
	f.rng = 777u;
	for (int tick = 1; tick <= 60; ++tick) {
		const float dvx = float((tick * 7) % 5) - 2.0f;
		const float dvz = float((tick * 3) % 5) - 2.0f;
		Step(e, dvx, dvz, tick, 0.5f, 3.0f, 0.08f, 0.012f);
		Step(f, dvx, dvz, tick, 0.5f, 3.0f, 0.08f, 0.012f);
	}
	KT1_CHECK_EQ(e.tiltX, f.tiltX);
	KT1_CHECK_EQ(e.tiltZ, f.tiltZ);
	KT1_CHECK_EQ(e.wobOffX, f.wobOffX);
	KT1_CHECK_EQ(e.wobOffZ, f.wobOffZ);
	KT1_CHECK_EQ(e.wobVelX, f.wobVelX);
	KT1_CHECK_EQ(e.wobVelZ, f.wobVelZ);
	KT1_CHECK_EQ(e.wobTgtX, f.wobTgtX);
	KT1_CHECK_EQ(e.wobTgtZ, f.wobTgtZ);
	KT1_CHECK_EQ(e.rng, f.rng);
}
