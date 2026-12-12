/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 TimedRules core cases, port 13-094: the spreading stun pulse.

#include <vector>

#include "Game/KT1/Core/TimedRules/StunPulse.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::TimedRules;

StunPulseConfig Cfg() { StunPulseConfig c; c.radius = 50; c.steps = 5; c.nearSeconds = 3; c.farSeconds = 1; c.reloadFrames = 40; return c; }

KT1_CASE("TMR-PULSE-1", "each step stuns only its own ring") {
	const StunPulseConfig c = Cfg();
	KT1_CHECK(InRing(c, 1, 0.0f));
	KT1_CHECK(InRing(c, 1, 10.0f));
	KT1_CHECK(!InRing(c, 2, 10.0f));
	KT1_CHECK(InRing(c, 2, 10.5f));
	KT1_CHECK(InRing(c, 5, 50.0f));
	KT1_CHECK(!InRing(c, 5, 50.5f));
	KT1_CHECK(!InRing(c, 6, 55.0f));
}

KT1_CASE("TMR-PULSE-2", "nearer rings stun longer") {
	const StunPulseConfig c = Cfg();
	KT1_CHECK_EQ(RingSeconds(c, 1), 3.0f);
	KT1_CHECK_EQ(RingSeconds(c, 3), 2.0f);
	KT1_CHECK_EQ(RingSeconds(c, 5), 1.0f);
}

KT1_CASE("TMR-PULSE-3", "a whole pulse stuns every unit in range once, nearest longest") {
	const StunPulseConfig c = Cfg();
	std::vector<PulseTarget> t = {{5, -1}, {25, -1}, {49, -1}, {60, -1}};
	std::vector<float> got(t.size(), 0.0f);
	for (int step = 1; step <= c.steps; ++step)
		for (const PulseHit& h : StunPulseStep(c, step, 100 + step, t)) got[h.index] += h.seconds;
	KT1_CHECK_EQ(got[0], 3.0f);
	KT1_CHECK_EQ(got[1], 2.0f);
	KT1_CHECK_EQ(got[2], 1.0f);
	KT1_CHECK_EQ(got[3], 0.0f);
}

KT1_CASE("TMR-PULSE-4", "a unit just stunned is safe until the weapon reloads") {
	const StunPulseConfig c = Cfg();
	std::vector<PulseTarget> t = {{5, -1}};
	KT1_CHECK_EQ(static_cast<int>(StunPulseStep(c, 1, 100, t).size()), 1);
	KT1_CHECK_EQ(t[0].protectedUntil, 140);
	KT1_CHECK_EQ(static_cast<int>(StunPulseStep(c, 1, 139, t).size()), 0);
	KT1_CHECK_EQ(static_cast<int>(StunPulseStep(c, 1, 140, t).size()), 1);
}

} // namespace
