/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/AbortNav, engine-free, over a fake roster (TASK 03-090): the per-player guard and the
// ENGINEER+COMMAND filter, the build gap, and the transport drop. Amounts are exact in float.

#include <cmath>
#include <vector>

#include "Game/KT1/Core/AbortNav/AbortNavState.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::AbortNav;

namespace {

constexpr int32_t BUILDER_DEF = 1, COMMAND_DEF = 2, PLAIN_DEF = 3;

// a fake roster: a builder and a command unit alive, a plain unit alive, a builder dead
State Roster() {
	State s;
	s.defs[BUILDER_DEF] = {true, false, 80, 16, 8, 49};
	s.defs[COMMAND_DEF] = {false, true, 0, 16, 16, 49};
	s.defs[PLAIN_DEF] = {false, false, 0, 16, 16, 49};
	return s;
}

std::vector<Fact> Units() {
	return {{10, BUILDER_DEF, true}, {11, PLAIN_DEF, true}, {12, BUILDER_DEF, false}, {13, COMMAND_DEF, true}};
}

} // namespace

KT1_CASE("ABORTNAV-GUARD", "a repeat inside 0.52 s from the same player is refused, another player is accepted; non-builders are filtered and the dead skipped") {
	State s = Roster();
	s.values.guardSteps = 5;   // 0.52 s at the original's 10 ticks a second (Start sets it with Rate::Every)

	KT1_CHECK(EligibleUnits(s, Units()) == std::vector<int32_t>({10, 13}));   // plain 11 filtered, dead 12 skipped
	KT1_CHECK(GuardOk(s, 0, 100));                                            // a first request stands
	Stamp(s, 0, 100);
	KT1_CHECK(!GuardOk(s, 0, 104));                                           // 4 ticks later: refused
	KT1_CHECK(GuardOk(s, 1, 104));                                            // another player: accepted
	KT1_CHECK(GuardOk(s, 0, 105));                                            // the guard's 5 ticks are over
}

KT1_CASE("ABORTNAV-MOBILE", "03-090: an immobile factory never consumes the interruption and a repeated engineer refocuses once") {
	const State s = Roster();
	const Fact factory{8, BUILDER_DEF, true, false};
	const Fact engineer{7, BUILDER_DEF, true, true};
	KT1_CHECK(EligibleUnits(s, {factory}).empty());
	KT1_CHECK(EligibleUnits(s, {factory, engineer, engineer}) == std::vector<int32_t>{7});
}

KT1_CASE("ABORTNAV-REFOCUS", "a batch only refocuses active guards, including those following an internal move") {
	constexpr int GUARD = 1, MOVE = 2, WAIT = 3;
	struct Order {
		int cmd, target;
		bool internal = false;
		int GetID() const { return cmd; }
		bool IsInternalOrder() const { return internal; }
		int GetNumParams() const { return 1; }
		int GetParam(int) const { return target; }
	};
	const std::vector<int32_t> interrupted{5, 7, 13};
	const auto target = [&](std::vector<Order> q) { return RefocusTarget(q, interrupted, GUARD, MOVE); };
	KT1_CHECK_EQ(target({{GUARD, 5}}), 5);
	KT1_CHECK_EQ(target({{MOVE, 0, true}, {GUARD, 13}}), 13);
	KT1_CHECK_EQ(target({{MOVE, 0}, {GUARD, 7}}), -1);
	KT1_CHECK_EQ(target({{WAIT, 0}, {GUARD, 7}}), -1);
	KT1_CHECK_EQ(target({{GUARD, 8}, {GUARD, 7}}), -1);
}

KT1_CASE("ABORTNAV-GAP", "gap 80 at a build distance of 80 starts the work where the builder stands; gap 81 ends the order") {
	const Def builder{true, false, 80, 16, 8, 49};   // larger footprint side 16
	const Def target{false, false, 0, 8, 24, 49};    // larger skirt side 24

	KT1_CHECK_EQ(Gap(builder, target, 120), 80.0f);
	KT1_CHECK(Gap(builder, target, 120) <= builder.buildDistance);   // starts work
	KT1_CHECK_EQ(Gap(builder, target, 121), 81.0f);
	KT1_CHECK(Gap(builder, target, 121) > builder.buildDistance);    // the order ends
}

KT1_CASE("ABORTNAV-DROP", "a stopped unloading transport close to its order point and goal and low above it drops now; high or still moving it does not") {
	const Values v;   // 164 elmos, 21 elmos, 1.52x hover, 0.052 elmos a step

	KT1_CHECK(TransportMayDrop(v, 0, 160, 20, 70, 48));      // 70 < 1.52 x 48
	KT1_CHECK(!TransportMayDrop(v, 0, 160, 20, 80, 48));     // too high above the goal
	KT1_CHECK(!TransportMayDrop(v, 1.0f, 160, 20, 70, 48));  // still moving
	KT1_CHECK(!TransportMayDrop(v, 0, 170, 20, 70, 48));     // too far from the order point
	KT1_CHECK(!TransportMayDrop(v, 0, 160, 22, 70, 48));     // too far from the navigator goal
	// 03-106: the roster's paced transports hover at 28 elmos and use the drop point directly.
	KT1_CHECK(TransportMayDrop(v, 0, 20, 20, 28, 28));
	KT1_CHECK(!TransportMayDrop(v, 0, 20, 20, 50, 28));
	KT1_CHECK(!TransportMayDrop(v, 0, 40, 40, 28, 28));
	KT1_CHECK(!TransportMayDrop(v, 1, 20, 20, 28, 28));
}

KT1_RATE_CASE("ABORTNAV-PACED-DROP", "the paced unload gate uses the same physical speed at both rates") {
	const int fps = testCase.StepsPerSecond();
	const float limit = fps == 10 ? 0.156f : 0.052f;   // DESIGN: 1.56 elmos per second
	const float approach = 1.2f / fps;
	const float over = std::nextafter(limit, 1.0f);
	KT1_CHECK(PacedTransportMayDrop(approach, 1, 28, 28));
	KT1_CHECK(PacedTransportMayDrop(limit, 21, 28, 28));
	KT1_CHECK(!PacedTransportMayDrop(over, 1, 28, 28));
	KT1_CHECK(!PacedTransportMayDrop(0, 22, 28, 28));
	KT1_CHECK(!PacedTransportMayDrop(0, 1, 50, 28));
	// The raw predicate still takes its supplied per-step limit without rescaling it.
	KT1_CHECK_EQ(TransportMayDrop({}, approach, 1, 1, 28, 28), fps != 10);
}

KT1_CASE("ABORTNAV-HOVER-KEY", "the hover height is the ground-hover key, else the air load height, else the fallback (03-090)") {
	const float hover = 3.0f, load = 12.0f;   // DESIGN: test values, elmos
	KT1_CHECK(KT1::Core::AbortNav::PickHover(&hover, &load, 49.0f) == 3.0f);
	KT1_CHECK(KT1::Core::AbortNav::PickHover(nullptr, &load, 49.0f) == 12.0f);
	KT1_CHECK(KT1::Core::AbortNav::PickHover(nullptr, nullptr, 49.0f) == 49.0f);   // DESIGN (§2): the Def fallback
}
