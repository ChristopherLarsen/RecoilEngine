/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move/HoverLean.h, engine-free: the hover lean banks with acceleration, the wobble drifts slowly (03-064).

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Core/Move/HoverLean.h"

using namespace KT1::Core::Move::HoverLean;

namespace {
struct Hull : State { Tilt t; };   // the wobble state with the unit's one tilt vector
void Step(Hull& h, float dvx, float dvz, int tick, float slope, float maxAccel, float factor, float speed) {
	KT1::Core::Move::HoverLean::Step(h, h.t, dvx, dvz, tick, slope, maxAccel, factor, speed);
}
void StepFrame(Hull& h, float vx, float vz, int frame, float slope, float maxAccel, float factor, float speed) {
	KT1::Core::Move::HoverLean::StepFrame(h, h.t, vx, vz, frame, slope, maxAccel, factor, speed);
}
float LeanX(const Hull& h, int frame) { return KT1::Core::Move::HoverLean::LeanX(h, h.t, frame); }
} // namespace

KT1_CASE("HOVER-LEAN", "slope 0.525 over maxAccel 10.5 with dv (2,-1): tilt (0.2,-0.1) after one step, x 0.36 after a second identical step; the state is x/z only, there is no y") {
	Hull s;
	Step(s, 2.0f, -1.0f, 1, 0.525f, 10.5f, 0.0f, 0.0f);
	KT1_CHECK(std::fabs(s.t.rx - 0.2f) < 1e-4f);
	KT1_CHECK(std::fabs(s.t.rz + 0.1f) < 1e-4f);
	Step(s, 2.0f, -1.0f, 2, 0.525f, 10.5f, 0.0f, 0.0f);
	KT1_CHECK(std::fabs(s.t.rx - 0.36f) < 1e-4f);
}

KT1_RATE_CASE("HOVER-LEAN-FRAME", "the same acceleration gives the reference tick's tilt after 0.1 s at any rate, and a steady speed lets it go by the tick") {
	// t1_eng_y at maximum acceleration: 3.8 map units/s^2, so the reference tick gains 0.038 map units a tick.
	Hull reference;
	Step(reference, 0.038f, -0.019f, 1, 0.5f, 3.8f, 0.0f, 0.0f);
	KT1_CHECK(std::fabs(reference.t.rx - 0.01f) < 1e-6f);
	const int sps = testCase.StepsPerSecond(), n = sps / 10;
	const float accel = 3.8f * 8 / static_cast<float>(sps * sps);
	Hull s;
	for (int f = 1; f <= n; ++f) StepFrame(s, accel * f, -accel / 2 * f, f, 0.5f, accel, 0.0f, 0.0f);
	KT1_CHECK(std::fabs(s.t.rx - reference.t.rx) < 1e-6f && std::fabs(s.t.rz - reference.t.rz) < 1e-6f);
	for (int f = n + 1; f <= 2 * n; ++f) StepFrame(s, accel * n, -accel / 2 * n, f, 0.5f, accel, 0.0f, 0.0f);
	KT1_CHECK(std::fabs(s.t.rx - reference.t.rx * TILT_RETAIN) < 1e-6f);
}

KT1_RATE_CASE("HOVER-LEAN-FULL", "steady full acceleration leans toward a tenth of the banking slope, not the whole of it") {
	const int sps = testCase.StepsPerSecond();
	const float accel = 3.8f * 8 / static_cast<float>(sps * sps);
	Hull h;
	for (int f = 1; f <= sps / 10; ++f) StepFrame(h, accel * f, 0.0f, f, 0.5f, accel, 0.0f, 0.0f);
	// the first tick blends in that share of the target: 0.1 * slope
	KT1_CHECK(std::fabs(h.t.rx / TILT_BLEND - 0.1f * 0.5f) < 1e-6f);
}

KT1_RATE_CASE("HOVER-LEAN-TICKS", "two seconds of wobble are the original's twenty ticks bit for bit at any rate; between two ticks the shown lean moves evenly") {
	const int n = testCase.StepsPerSecond() / 10;
	Hull ticks, s;
	ticks.rng = s.rng = 4242u;
	for (int t = 1; t <= 20; ++t) {
		const float before = ticks.t.rx + ticks.wobOffX;
		Step(ticks, 0.0f, 0.0f, t, 0.0f, 0.0f, 0.1f, 0.01f);
		const float after = ticks.t.rx + ticks.wobOffX;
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

KT1_RATE_CASE("HOVER-LEAN-RECOIL", "a hover unit's shots do not rock it: the impulse gathers and the tilt is the lean alone; held still by a layer change, it leans back") {
	namespace Recoil = KT1::Core::Recoil;
	const int n = testCase.StepsPerSecond() / 10;
	Hull fired, quiet;
	Recoil::Add(fired.t, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, Recoil::BLEND);
	for (int f = n; f < 11 * n; ++f) {
		StepFrame(fired, 0.1f, 0.0f, f, 0.5f, 3.8f, 0.0f, 0.0f);
		StepFrame(quiet, 0.1f, 0.0f, f, 0.5f, 3.8f, 0.0f, 0.0f);
		KT1_CHECK(fired.t.rx == quiet.t.rx && fired.t.vx == Recoil::BLEND);
	}
	const float lean = quiet.t.rx;
	KT1_CHECK(lean != 0.0f);
	// PARITY:faf-re unit/CUnitMotion.cpp:1905-1942: the drive is held while the layer changes, the lean runs on, back to level
	for (int f = 11 * n; f < 13 * n; ++f) StepFrame(quiet, 0.0f, 0.0f, f, 0.5f, 3.8f, 0.0f, 0.0f);
	const float stopped = quiet.t.rx;
	KT1_CHECK(stopped != lean);
	for (int f = 13 * n; f < 200 * n; ++f) StepFrame(quiet, 0.0f, 0.0f, f, 0.5f, 3.8f, 0.0f, 0.0f);
	KT1_CHECK(std::fabs(quiet.t.rx) < 1e-3f && std::fabs(quiet.t.rx) < std::fabs(stopped));
}

KT1_RATE_CASE("HOVER-LEAN-HELD", "an immobile or stunned hover unit's lean and wobble stand still, and let go it goes on from there without a jolt") {
	const int n = testCase.StepsPerSecond() / 10;
	Hull h;
	h.rng = 12345u;
	int f = n;
	for (; f < 11 * n; ++f) StepFrame(h, 0.1f, 0.0f, f, 0.5f, 3.8f, 0.1f, 0.01f);
	const Hull was = h;
	KT1_CHECK(was.t.rx != 0.0f && was.wobOffX != 0.0f);
	for (; f < 31 * n; ++f) {
		KT1::Core::Move::HoverLean::HoldFrame(h, h.t, 0.0f, 0.0f, f);
		KT1_CHECK(h.t.rx == was.t.rx && h.t.rz == was.t.rz && h.wobOffX == was.wobOffX && h.wobOffZ == was.wobOffZ);
		KT1_CHECK(h.wobVelX == was.wobVelX && h.wobTgtX == was.wobTgtX && h.rng == was.rng);
		if (f >= 12 * n) KT1_CHECK_EQ(LeanX(h, f), was.t.rx + was.wobOffX);
	}
	Hull still = h;
	still.prevVelX = 0.0f;
	StepFrame(h, 0.0f, 0.0f, f, 0.5f, 3.8f, 0.1f, 0.01f);
	StepFrame(still, 0.0f, 0.0f, f, 0.5f, 3.8f, 0.1f, 0.01f);
	KT1_CHECK(h.t.rx == still.t.rx && h.t.rx != was.t.rx);
}

KT1_RATE_CASE("HOVER-LEAN-ASHORE", "a floating unit that comes ashore rocking stands on the plain ground normal; its tilt is kept and shows again on the water") {
	namespace Recoil = KT1::Core::Recoil;
	const int n = testCase.StepsPerSecond() / 10;
	Hull h;
	Recoil::Add(h.t, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, Recoil::BLEND);
	Recoil::StepFrame(h.t, 0, true);
	const float left = h.t.rx;
	KT1_CHECK(left != 0.0f);
	for (int f = n; f < 5 * n; ++f) {
		Recoil::StepFrame(h.t, f, false);
		const Tilt ashore = ShownOnGround(false, h, h.t, f);
		KT1_CHECK(ashore.rx == 0.0f && ashore.rz == 0.0f && h.t.rx == left);
	}
	KT1_CHECK(Recoil::ShownTilt(h.t, 5 * n - 1).rx == left);
	KT1_CHECK(ShownOnGround(true, h, h.t, 5 * n - 1).rx == LeanX(h, 5 * n - 1));
}

KT1_RATE_CASE("HOVER-LEAN-SETTLES", "a hull that stops still leaning is not settled until its lean is out of sight; missing every other step until then would right it at half pace") {
	const int every = TickSteps();
	Hull all, half;
	all.t.rx = half.t.rx = -0.046f;   // 2.6 degrees back, as a scout that has just braked (L22708)
	KT1_CHECK(!Settled(all.t));
	int settled = 0;
	for (int f = 1; f <= 60 * every && settled == 0; ++f) {
		StepFrame(all, 0.0f, 0.0f, f, 0.5f, 0.04f, 0.0f, 0.0f);
		if (Settled(all.t)) settled = f;
	}
	KT1_CHECK_EQ(settled, 28 * every);   // 0.046 x 0.8^28 is the first under 0.0001
	KT1_CHECK(Settled(Tilt{}) && !Settled(Tilt{0.0f, 0.001f}));
	for (int f = 1; f <= 10 * every; ++f)
		if (f % 2 == 0) StepFrame(half, 0.0f, 0.0f, f, 0.5f, 0.04f, 0.0f, 0.0f);
	KT1_CHECK(half.t.rx < -0.046f * 0.8f * 0.8f * 0.8f * 0.8f * 0.8f * 0.8f);   // ten ticks, at most five of them taken: what the half rate did
}

KT1_CASE("HOVER-LEAN-WOBBLE", "factor 0.1, speed 0.01: no re-roll on tick 1, re-roll on tick 5 inside [-0.1, 0.1]; over 120 steps the velocity stays within the speed and moves by at most the capped acceleration each step, everything finite") {
	Hull s;
	s.rng = 12345u;
	for (int tick = 1; tick <= 120; ++tick) {
		const float pvx = s.wobVelX, pvz = s.wobVelZ;
		Step(s, 0.0f, 0.0f, tick, 0.0f, 0.0f, 0.1f, 0.01f);
		if (tick == 1) {
			KT1_CHECK_EQ(s.wobTgtX, 0.0f);
			KT1_CHECK_EQ(s.wobTgtZ, 0.0f);
		}
		if (tick == 5) {
			KT1_CHECK(std::fabs(s.wobTgtX) <= 0.1f + 1e-6f);
			KT1_CHECK(std::fabs(s.wobTgtZ) <= 0.1f + 1e-6f);
			KT1_CHECK(s.wobTgtX != 0.0f || s.wobTgtZ != 0.0f);
		}
		const float dvx = s.wobVelX - pvx, dvz = s.wobVelZ - pvz;
		KT1_CHECK(std::sqrt(s.wobVelX * s.wobVelX + s.wobVelZ * s.wobVelZ) <= 0.01f + 1e-6f);
		KT1_CHECK(std::sqrt(dvx * dvx + dvz * dvz) <= 0.1f * 0.01f + 1e-6f);
		KT1_CHECK(std::isfinite(s.wobVelX) && std::isfinite(s.wobVelZ));
		KT1_CHECK(std::isfinite(s.wobOffX) && std::isfinite(s.wobOffZ));
	}
}

KT1_CASE("HOVER-LEAN-GUARDS", "maxAccel 0 or slope 0 keeps the tilt at zero; speed 0 keeps the wobble at zero despite a factor, factor 0 keeps its target at zero; two same-seed states fed identical steps match exactly after 60 steps") {
	Hull a;
	for (int tick = 1; tick <= 30; ++tick)
		Step(a, 2.0f, -1.0f, tick, 0.525f, 0.0f, 0.0f, 0.0f);
	KT1_CHECK_EQ(a.t.rx, 0.0f);
	KT1_CHECK_EQ(a.t.rz, 0.0f);

	Hull b;
	for (int tick = 1; tick <= 30; ++tick)
		Step(b, 2.0f, -1.0f, tick, 0.0f, 10.5f, 0.0f, 0.0f);
	KT1_CHECK_EQ(b.t.rx, 0.0f);
	KT1_CHECK_EQ(b.t.rz, 0.0f);

	Hull c;
	c.rng = 999u;
	for (int tick = 1; tick <= 60; ++tick)
		Step(c, 0.0f, 0.0f, tick, 0.0f, 0.0f, 0.1f, 0.0f);
	KT1_CHECK_EQ(c.wobVelX, 0.0f);
	KT1_CHECK_EQ(c.wobVelZ, 0.0f);
	KT1_CHECK_EQ(c.wobOffX, 0.0f);
	KT1_CHECK_EQ(c.wobOffZ, 0.0f);

	Hull d;
	d.rng = 999u;
	for (int tick = 1; tick <= 60; ++tick)
		Step(d, 0.0f, 0.0f, tick, 0.0f, 0.0f, 0.0f, 0.01f);
	KT1_CHECK_EQ(d.wobTgtX, 0.0f);
	KT1_CHECK_EQ(d.wobTgtZ, 0.0f);
	KT1_CHECK_EQ(d.wobVelX, 0.0f);
	KT1_CHECK_EQ(d.wobVelZ, 0.0f);
	KT1_CHECK_EQ(d.wobOffX, 0.0f);
	KT1_CHECK_EQ(d.wobOffZ, 0.0f);

	Hull e, f;
	e.rng = 777u;
	f.rng = 777u;
	for (int tick = 1; tick <= 60; ++tick) {
		const float dvx = float((tick * 7) % 5) - 2.0f;
		const float dvz = float((tick * 3) % 5) - 2.0f;
		Step(e, dvx, dvz, tick, 0.5f, 3.0f, 0.08f, 0.012f);
		Step(f, dvx, dvz, tick, 0.5f, 3.0f, 0.08f, 0.012f);
	}
	KT1_CHECK_EQ(e.t.rx, f.t.rx);
	KT1_CHECK_EQ(e.t.rz, f.t.rz);
	KT1_CHECK_EQ(e.wobOffX, f.wobOffX);
	KT1_CHECK_EQ(e.wobOffZ, f.wobOffZ);
	KT1_CHECK_EQ(e.wobVelX, f.wobVelX);
	KT1_CHECK_EQ(e.wobVelZ, f.wobVelZ);
	KT1_CHECK_EQ(e.wobTgtX, f.wobTgtX);
	KT1_CHECK_EQ(e.wobTgtZ, f.wobTgtZ);
	KT1_CHECK_EQ(e.rng, f.rng);
}
