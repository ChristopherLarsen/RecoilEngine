/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/UnitAnim/HoverPose.h, engine-free: hover lean with acceleration, slow wobble, orientation (03-064, 03-065).

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Core/UnitAnim/HoverPose.h"

using namespace KT1::Core::UnitAnim;

KT1_CASE("HOVER-LEAN-ACCEL", "forward acceleration pitches the nose down, sideways acceleration rolls, a zero bank factor keeps the axis level") {
	const HoverPose a = HoverLeanTarget(0.2f, 0.0f, 1.0f, 1.0f, 7, 0);
	const HoverPose lvl = HoverLeanTarget(0.0f, 0.0f, 1.0f, 1.0f, 7, 0);
	KT1_CHECK(a.pitch < lvl.pitch);
	KT1_CHECK(std::fabs((lvl.pitch - a.pitch) - 0.2f * HOVER_LEAN_PER_ACCEL) < 1e-5f);
	const HoverPose r = HoverLeanTarget(0.0f, 0.2f, 1.0f, 1.0f, 7, 0);
	KT1_CHECK(r.roll > lvl.roll);
	const HoverPose z = HoverLeanTarget(0.2f, 0.2f, 0.0f, 0.0f, 7, 0);
	KT1_CHECK(std::fabs(z.pitch - lvl.pitch) < 1e-6f && std::fabs(z.roll - lvl.roll) < 1e-6f);
	const HoverPose big = HoverLeanTarget(50.0f, 0.0f, 1.0f, 1.0f, 7, 0);   // capped, wobble on top
	KT1_CHECK(big.pitch >= -HOVER_LEAN_MAX - HOVER_WOBBLE_AMP - 1e-5f);
}

KT1_CASE("HOVER-LEAN-BANK", "a larger bank factor leans further, in proportion below the cap") {
	const HoverPose lvl = HoverLeanTarget(0, 0, 1, 1, 3, 10);
	const HoverPose one = HoverLeanTarget(0.1f, 0, 1.0f, 1.0f, 3, 10);
	const HoverPose two = HoverLeanTarget(0.1f, 0, 2.0f, 1.0f, 3, 10);
	KT1_CHECK(std::fabs((lvl.pitch - two.pitch) - 2.0f * (lvl.pitch - one.pitch)) < 1e-5f);
}

KT1_CASE("HOVER-WOBBLE", "the wobble is bounded, deterministic, slow, and differs between units") {
	float maxStep = 0, maxAbs = 0, diff = 0;
	float prev = HoverWobble(11, 0, 0);
	for (int f = 1; f < 400; f++) {
		const float w = HoverWobble(11, f, 0);
		maxStep = std::max(maxStep, std::fabs(w - prev));
		maxAbs = std::max(maxAbs, std::fabs(w));
		diff += std::fabs(w - HoverWobble(12, f, 0));
		KT1_CHECK_EQ(w, HoverWobble(11, f, 0));
		prev = w;
	}
	KT1_CHECK(maxAbs <= 1.0f);
	KT1_CHECK(maxStep < 0.1f);   // no jump between frames, also across a knot
	KT1_CHECK(diff > 1.0f);
	KT1_CHECK(std::fabs(HoverWobble(11, 5, 0) - HoverWobble(11, 5, 1)) > 1e-4f);   // the two axes do not move together
	KT1_CHECK(std::fabs(HoverWobble(11, -5, 0)) <= 1.0f);
}

KT1_CASE("HOVER-ORIENT", "orientation tips nose down while falling, follows slope, flattens with elevation") {
	const HoverPose flat = HoverOrientTarget(0, 0, 1, 1, 0, 0, 0, 0, 5, 20);
	const HoverPose fall = HoverOrientTarget(0, 0, 1, 1, 0, 0, 1.0f, 0, 5, 20);
	KT1_CHECK(std::fabs((flat.pitch - fall.pitch) - HOVER_DROP_PITCH) < 1e-5f);
	const HoverPose slope = HoverOrientTarget(0, 0, 1, 1, 0.2f, -0.1f, 0, 0, 5, 20);
	KT1_CHECK(std::fabs(slope.pitch - flat.pitch - 0.2f) < 1e-5f);
	KT1_CHECK(std::fabs(slope.roll - flat.roll + 0.1f) < 1e-5f);
	const HoverPose high = HoverOrientTarget(0, 0, 1, 1, 0.2f, 0, 0, 100.0f, 5, 20);
	KT1_CHECK(high.pitch - flat.pitch < 0.2f * 0.5f);
	const HoverPose up = HoverOrientTarget(0, 0, 1, 1, 0, 0, -3.0f, 0, 5, 20);   // rising: no nose-down
	KT1_CHECK_EQ(up.pitch, flat.pitch);
}

KT1_CASE("HOVER-POSE-STEP", "the kept pose settles on a steady target and never overshoots") {
	HoverPose p;
	const HoverPose t{0.2f, -0.1f};
	float last = 0;
	for (int i = 0; i < 60; i++) {
		HoverPoseStep(p, t);
		KT1_CHECK(p.pitch <= 0.2f && p.pitch >= last);
		last = p.pitch;
	}
	KT1_CHECK(std::fabs(p.pitch - 0.2f) < 1e-3f && std::fabs(p.roll + 0.1f) < 1e-3f);
}
