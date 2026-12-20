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
