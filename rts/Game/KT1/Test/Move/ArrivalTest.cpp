/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
// KT1 regression cases for queued movement and exact goals.

#include "../KT1Test.h"

#include <vector>

#include "Game/KT1/Core/Move/Arrival.h"

using namespace KT1::Core::Move;

namespace {

struct TravelCommand {
	int id;
	int GetID() const { return id; }
};

} // namespace

KT1_CASE("MOVE-THROUGH-QUEUE", "03-101: ground and hover carry speed across consecutive moves, including cut waypoints") {
	using namespace KT1::Core::Orders;
	using Queue = std::vector<TravelCommand>;
	constexpr int move = 10, patrol = 15, fight = 16, attack = 20, guard = 25;
	for (const int id: {move, patrol, fight, attack, guard, CUSTOM_WAYPOINT, CUSTOM_AMOVE}) {
		KT1_CHECK(SpeedThrough(Queue{{move}, {id}}));
		KT1_CHECK(SpeedThrough(Queue{{id}, {move}}));
	}
	KT1_CHECK(!SpeedThrough(Queue{}));
	KT1_CHECK(!SpeedThrough(Queue{{move}}));
	for (const int barrier: {0, 5, 40, 50, 90, -1}) {
		KT1_CHECK(!SpeedThrough(Queue{{move}, {barrier}, {move}}));
		KT1_CHECK(!SpeedThrough(Queue{{barrier}, {move}}));
	}
}

KT1_CASE("MOVE-THROUGH-LATE", "03-101/102: appending during braking cancels the final stop but preserves a gap queue or explicit stop") {
	KT1_CHECK(!ResumeTravel(true, false, false, false));
	KT1_CHECK(ResumeTravel(true, false, false, true));
	KT1_CHECK(!ResumeTravel(true, true, false, true));
	KT1_CHECK(!ResumeTravel(true, false, true, true));
	KT1_CHECK(!ResumeTravel(false, false, false, true));
}

KT1_CASE("MOVE-EXACT-START", "03-091: starting inside a discarded radius asks for the skipped path only if still outside the tighter one") {
	const auto shortMove = CheckTighterGoal(36, 4, true, false);
	KT1_CHECK(!shortMove.arrived && shortMove.requestPath);
	const auto alreadyRequested = CheckTighterGoal(36, 4, false, false);
	KT1_CHECK(!alreadyRequested.arrived && !alreadyRequested.requestPath);
	const auto raw = CheckTighterGoal(36, 4, true, true);
	KT1_CHECK(!raw.arrived && !raw.requestPath);
	const auto onRadius = CheckTighterGoal(16, 4, true, false);
	KT1_CHECK(onRadius.arrived && !onRadius.requestPath);
}

KT1_CASE("MOVE-HOVER-POINT", "03-103: crossing a waypoint reaches it exactly, even between command polls") {
	float remaining = 13;
	const float speed = 10;
	for (int tick = 0; tick < 5; ++tick) {
		remaining -= ReachHoverPoint(remaining, speed) ? remaining : speed;
		KT1_CHECK(remaining == (tick == 0 ? 3 : 0));
	}
	KT1_CHECK(!ReachHoverPoint(40, speed));
}

KT1_CASE("MOVE-BLOCKED-RESTART", "03-113: restart respects both the current speed cap and free room to the next stop") {
	KT1_CHECK(RestartStep(3, 6, 8) == 3);
	KT1_CHECK(RestartStep(3, 2, 8) == 2);
	KT1_CHECK(RestartStep(3, 6, 1) == 1);
	KT1_CHECK(RestartStep(3, 6, 0) == 0);
	KT1_CHECK(RestartStep(3, 6, -2) == 0);
}
