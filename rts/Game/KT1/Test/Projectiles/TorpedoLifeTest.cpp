/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 torpedo life cases (torpedo-ttl-detonate): a torpedo runs while it has time and detonates in place the step it runs out.

#include "Game/KT1/Core/Projectiles/TorpedoLife.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Projectiles;
} // namespace

KT1_CASE("PRJ-TORPEDO-TTL", "a torpedo runs while ttl is left and detonates the step it reaches 0, never sinking past it") {
	KT1_CHECK(TorpedoStepOf(5) == TorpedoStep::Run);
	KT1_CHECK(TorpedoStepOf(1) == TorpedoStep::Run);
	KT1_CHECK(TorpedoStepOf(0) == TorpedoStep::Detonate);
	KT1_CHECK(TorpedoStepOf(-3) == TorpedoStep::Detonate);
	// a 10-step life: 9 running steps, the 10th detonates
	int ttl = 10, running = 0, detonatedAt = -1;
	for (int step = 1; step <= 20 && detonatedAt < 0; ++step) {
		if (TorpedoStepOf(--ttl) == TorpedoStep::Run) ++running;
		else detonatedAt = step;
	}
	KT1_CHECK_EQ(running, 9);
	KT1_CHECK_EQ(detonatedAt, 10);
}

KT1_CASE("PRJ-TORPEDO-DROP-REACH", "CO12: an aircraft drops its torpedoes within the weapon's range of itself, ahead, and not by the way they fall") {
	const float cos30 = 0.8660254f;   // UEA0204: MaxRadius 42, MinRadius 4, HeadingArcRange 30 (UEA0204_unit.bp:217-220), elmos
	const auto reach = [&](float x, float z) { return AirTorpedoInReach(x, z, 0.0f, 2.0f, 336.0f, 32.0f, cos30); };
	KT1_CHECK(reach(0.0f, 335.0f) && !reach(0.0f, 337.0f));
	KT1_CHECK(!reach(0.0f, 477.0f));   // where ours let the first one go, L21923
	KT1_CHECK(!reach(0.0f, 32.0f) && reach(0.0f, 33.0f));
	KT1_CHECK(reach(110.0f, 200.0f) && !reach(120.0f, 200.0f));   // 28.8 and 31.0 degrees aside
	KT1_CHECK(!reach(0.0f, -200.0f));
	KT1_CHECK(AirTorpedoInReach(200.0f, -20.0f, 0.0f, 1.0f, 336.0f, 0.0f, -0.5f) && !AirTorpedoInReach(0.0f, -200.0f, 0.0f, 1.0f, 336.0f, 0.0f, -0.5f));
}

KT1_CASE("PRJ-SHOT-ENDS-IN-PLACE", "a bolt or steered missile explodes where it is the step its time runs out, once, and not after a hit") {
	int ttl = 3, ends = 0, endedAt = 0;
	bool live = true;
	for (int step = 1; step <= 10; ++step) {
		--ttl;
		if (EndsInPlace(ttl, live, false)) { ++ends; endedAt = step; }
		live = live && ttl >= 0;
	}
	KT1_CHECK_EQ(ends, 1);
	KT1_CHECK_EQ(endedAt, 4);
	KT1_CHECK(!EndsInPlace(-1, false, false) && !EndsInPlace(-1, true, true) && !EndsInPlace(0, true, false));
}

KT1_CASE("PRJ-LASER-LIFE", "a laser cannon's shot lives as long as its own flight time when that is longer than its range takes") {
	KT1_CHECK_EQ(LaserLife(40, 90, false), 90);
	KT1_CHECK_EQ(LaserLife(40, 10, false), 40);
	KT1_CHECK_EQ(LaserLife(40, 0, false), 40);    // no flight time of its own
	KT1_CHECK_EQ(LaserLife(40, 90, true), 40);    // one that bursts at its range still does
}

KT1_CASE("PRJ-TORPEDO-GAIN", "a torpedo gains its own acceleration up to its top speed; a steered one or one without gains nothing here") {
	KT1_CHECK_EQ(TorpedoSpeed(1.0f, false, 0.5f, 4.0f), 1.5f);
	KT1_CHECK_EQ(TorpedoSpeed(3.75f, false, 0.5f, 4.0f), 4.0f);
	KT1_CHECK_EQ(TorpedoSpeed(5.0f, false, 0.5f, 4.0f), 5.0f);
	KT1_CHECK_EQ(TorpedoSpeed(1.0f, true, 0.5f, 4.0f), 1.0f);
	KT1_CHECK_EQ(TorpedoSpeed(1.0f, false, 0.0f, 4.0f), 1.0f);
}
