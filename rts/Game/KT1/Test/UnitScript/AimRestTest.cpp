/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: the aimed mount's rest pose (Core/UnitScript/AimRest.h), DS-000044.

#include "Game/KT1/Core/UnitScript/AimRest.h"
#include "Game/KT1/Test/KT1Test.h"

#include <vector>

using namespace KT1::Core::UnitScript;

namespace {

// Steps frames [from, to) and returns the first frame that rests the mount, or -1.
int FirstRest(int from, int to, int& aimFrame, bool& rested, int restDelay, int stunFrom, int stunTo) {
	for (int f = from; f < to; ++f) {
		const AimRestStep s = AimRestTick(f, aimFrame, rested, restDelay, f >= stunFrom && f < stunTo);
		if (s == AimRestStep::Rest) { rested = true; return f; }
		if (s == AimRestStep::Clear) rested = false;
	}
	return -1;
}

} // namespace

KT1_CASE("AIMREST-01", "aim rest: an unstunned mount with no fresh aim rests once the rest delay passes") {
	int aim = 100; bool rested = false;
	KT1_CHECK_EQ(FirstRest(100, 400, aim, rested, 90, -1, -1), 191);
}

KT1_CASE("AIMREST-02", "aim rest: a stun across the rest delay holds the mount, and the delay restarts at the stun's end") {
	int aim = 100; bool rested = false;
	KT1_CHECK_EQ(FirstRest(100, 400, aim, rested, 90, 104, 224), 314);   // 120-frame stun; last stunned frame 223 + 90 + 1
	KT1_CHECK(rested);
}

KT1_CASE("AIMREST-03", "aim rest: a mount never aimed is never rested, stunned or not") {
	int aim = AIM_NEVER; bool rested = false;
	KT1_CHECK_EQ(FirstRest(0, 400, aim, rested, 90, 50, 150), -1);
	KT1_CHECK_EQ(aim, AIM_NEVER);
}

KT1_CASE("AIMREST-04", "aim rest: an already rested mount stays put through a stun and re-issues rest only a full delay after the stun") {
	int aim = 0; bool rested = false;
	KT1_CHECK_EQ(FirstRest(0, 200, aim, rested, 90, -1, -1), 91);
	KT1_CHECK_EQ(FirstRest(200, 400, aim, rested, 90, 210, 220), 310);   // last stunned frame 219 + 90 + 1; already at rest, so no visible slew
}

KT1_CASE("AIMREST-05", "aim rest: a weapon with its own target check interval rests after that, not the unit-wide delay") {
	KT1_CHECK_EQ(RestDelayFor(6, 30), 6);     // 0.6 s at 10 steps per second
	KT1_CHECK_EQ(RestDelayFor(0, 30), 30);    // no scan_interval: the unit-wide delay
	KT1_CHECK_EQ(RestDelayFor(-1, 30), 30);
	int aim = 100; bool rested = false;
	KT1_CHECK_EQ(FirstRest(100, 400, aim, rested, RestDelayFor(6, 30), -1, -1), 107);
}

KT1_CASE("AIMREST-06", "aim rest: two mounts on one unit rest on their own intervals") {
	int fastAim = 0, slowAim = 0; bool fast = false, slow = false;
	KT1_CHECK_EQ(FirstRest(0, 100, fastAim, fast, RestDelayFor(2, 30), -1, -1), 3);
	KT1_CHECK_EQ(FirstRest(0, 100, slowAim, slow, RestDelayFor(10, 30), -1, -1), 11);
}

KT1_CASE("AIMREST-07", "aim rest: a gun that holds its target never turns home between two asks, however short its check interval") {
	int aim = 0; bool rested = false;
	for (int ask = 0; ask < 90; ask += 15) {   // the engine asks every 15 frames
		aim = ask;
		KT1_CHECK_EQ(FirstRest(ask, ask + 15, aim, rested, RestDelayFor(6, 90, 15), -1, -1), -1);
	}
	KT1_CHECK_EQ(FirstRest(75, 200, aim, rested, RestDelayFor(6, 90, 15), -1, -1), 91);   // the target is gone: home after the last ask
	KT1_CHECK_EQ(RestDelayFor(30, 90, 15), 30);
}

KT1_CASE("AIMREST-08", "aim rest: a gun switched off does not turn home the mount that the other gun aims (N45)") {
	struct Gun { int turret, barrel, aimFrame, delay; };
	const auto delayOf = [](const Gun& g) { return g.delay; };
	std::vector<Gun> bot{{4, 5, 100, 19}, {4, 5, 190, 23}};   // T3-LAND-ASSAULT-Z after a mode change: both on one mount
	KT1_CHECK(MountInUse(bot, 0, 200, delayOf));
	KT1_CHECK(MountInUse(bot, 0, 213, delayOf));
	KT1_CHECK(!MountInUse(bot, 0, 214, delayOf));             // the other one has stopped too: home
	bot[1].aimFrame = AIM_NEVER - 999;
	KT1_CHECK(!MountInUse(bot, 0, 200, delayOf));
	const std::vector<Gun> apart{{4, 5, 100, 19}, {6, 7, 190, 23}, {-1, -1, 195, 23}};
	KT1_CHECK(!MountInUse(apart, 0, 200, delayOf) && !MountInUse(apart, 2, 200, delayOf));   // mounts of their own, or none
}

KT1_CASE("AIMREST-10", "torso at work: a command unit that never aimed goes home after its work, the rest delay counted from its end") {
	const int delay = RestDelayFor(5, 30, 3);
	int aim = AIM_NEVER; bool rested = true;
	KT1_CHECK_EQ(FirstRest(0, 100, aim, rested, delay, -1, -1), -1);   // never aimed, never worked: nothing to do
	for (int f = 100; f <= 250; ++f) {                                 // the work holds the mount, as RestCommandTorso does
		aim = f; rested = false;
		KT1_CHECK(AimRestTick(f, aim, rested, delay, false) != AimRestStep::Rest);
	}
	KT1_CHECK_EQ(FirstRest(251, 400, aim, rested, delay, -1, -1), 256);
}

KT1_CASE("AIMREST-09", "torso rest: a command unit's torso goes home after the main gun's reset time, not while it builds or is stunned") {
	const int delay = RestDelayFor(5, 30, 3);   // PARITY: 0.5 s at 10 steps a second (CAimManipulator.cpp:898-909); reaim 3
	KT1_CHECK_EQ(delay, 5);
	KT1_CHECK(!TorsoRestDue(105, 100, delay, false, false));   // still within the reset time
	KT1_CHECK(TorsoRestDue(106, 100, delay, false, false));    // the first step after it
	KT1_CHECK(!TorsoRestDue(300, 100, delay, true, false));    // building: the arm has the torso
	KT1_CHECK(TorsoRestDue(301, 100, delay, false, false));    // the build ended long after the last aim: home at once
	KT1_CHECK(!TorsoRestDue(300, 100, delay, false, true));    // stunned: it holds
	KT1_CHECK(TorsoRestDue(0, -1000000000, delay, false, false));   // never aimed: at rest, a no-op turn
}
