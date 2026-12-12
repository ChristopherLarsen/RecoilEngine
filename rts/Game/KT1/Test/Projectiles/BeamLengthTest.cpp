/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 collision-beam length cases (07-007): reach and sweep, the resolved length, and the tick gate, worked by hand.

#include <array>
#include <cmath>

#include "Game/KT1/Core/Projectiles/BeamLength.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Projectiles;
bool Near(float a, float b, float tol) { return std::fabs(a - b) <= tol; }

// one MotionTick-style run: enable preloads the counter to the interval; each tick a due counter
// checks and resets to 0, any other tick increments it. Returns which ticks (from 1) checked.
std::array<bool, 5> DueTicks(int interval, int ticks, bool enabled, bool alive) {
	std::array<bool, 5> due{};
	int counter = interval;
	for (int tick = 1; tick <= ticks; ++tick) {
		const int prev = counter;
		const bool isDue = Due(interval, prev, enabled, alive);
		counter = prev + 1;
		if (isDue) {
			due[tick - 1] = true;
			counter = 0;
		}
	}
	return due;
}
} // namespace

KT1_CASE("PRJ-BEAMLEN-REACH", "07-007: a positive reach override wins and 0 falls back; the sweep scales by reach over planar length, capped, so a vertical beam sweeps at unit scale") {
	KT1_CHECK_EQ(ResolveReach(52.5f, 30.0f), 52.5f);
	KT1_CHECK_EQ(ResolveReach(0.0f, 30.0f), 30.0f);
	KT1_CHECK_EQ(ResolveReach(-4.0f, 30.0f), 30.0f);
	// planar part of the reach segment is 52.5 x 0.1 = 5.25, scale 10 capped to 5.05: 52.5 x 5.05
	KT1_CHECK(Near(SweepLength(V3{0, 0, 0}, V3{0.1f, 0.995f, 0}, 52.5f), 265.125f, 0.01f));
	// vertical: no planar part, unit scale
	KT1_CHECK_EQ(SweepLength(V3{10, 20, 30}, V3{0, 1, 0}, 52.5f), 52.5f);
	// horizontal: planar length equals the reach, unit scale
	KT1_CHECK(Near(SweepLength(V3{0, 0, 0}, V3{1, 0, 0}, 52.5f), 52.5f, 0.01f));
}

KT1_CASE("PRJ-BEAMLEN-LENGTH", "07-007: the strictly nearer of entity and surface wins, a tie keeps the entity, neither hit gives the reach") {
	KT1_CHECK_EQ(ResolveLength(30.25f, 52.5f, 52.5f), 30.25f);
	KT1_CHECK_EQ(ResolveLength(30.25f, 20.5f, 52.5f), 20.5f);
	KT1_CHECK_EQ(ResolveLength(30.25f, 30.25f, 52.5f), 30.25f); // tie: entity stands
	KT1_CHECK_EQ(ResolveLength(-1.0f, -1.0f, 52.5f), 52.5f);
	KT1_CHECK_EQ(ResolveLength(-1.0f, 20.5f, 52.5f), 20.5f);
	KT1_CHECK_EQ(ResolveLength(30.25f, -1.0f, 52.5f), 30.25f);
}

KT1_CASE("PRJ-BEAMLEN-GATE", "07-007: interval 0 checks every tick, interval 1 checks ticks 1 and 3 (period interval + 1), and disabled or dead never checks") {
	const std::array<bool, 5> every = DueTicks(0, 3, true, true);
	KT1_CHECK(every[0] && every[1] && every[2]);

	const std::array<bool, 5> alternate = DueTicks(1, 5, true, true);
	KT1_CHECK(alternate[0] && !alternate[1] && alternate[2] && !alternate[3] && alternate[4]);

	const std::array<bool, 5> disabledTicks = DueTicks(0, 3, false, true);
	KT1_CHECK(!disabledTicks[0] && !disabledTicks[1] && !disabledTicks[2]);

	const std::array<bool, 5> deadTicks = DueTicks(1, 3, true, false);
	KT1_CHECK(!deadTicks[0] && !deadTicks[1] && !deadTicks[2]);

	KT1_CHECK(Due(1, 1, true, true));
	KT1_CHECK(!Due(1, 0, true, true));
	KT1_CHECK(Due(0, 0, true, true));
	KT1_CHECK(!Due(0, 0, false, true));
	KT1_CHECK(!Due(0, 0, true, false));
}
