/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core cases of a common army's seats (Core/MatchStart/Seats.h): lua.nx2 lua/simInit.lua:479-538.

#include "Game/KT1/Core/MatchStart/Seats.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::MatchStart;

KT1_CASE("START-COMMON-SEATS", "PARITY:lua.nx2 lua/simInit.lua:479-538: each further player of a common army brings a commander: one seat each") {
	KT1_CHECK(FurtherSeats("", {{0, 1}, {1, 1}}).empty());
	const auto bare = FurtherSeats("", {{0, 3}});
	KT1_CHECK(bare.size() == 2 && bare[0].team == 0 && bare[0].side.empty() && bare[1].point == -1);
	const auto listed = FurtherSeats("2:The Grey:5,0:Human:-1,0:Human:3", {{0, 3}, {2, 2}});
	KT1_CHECK(listed.size() == 3);
	KT1_CHECK(listed[0].point == -1 && listed[1].point == 3 && listed[2].side == "The Grey" && listed[2].point == 5);
	KT1_CHECK(FurtherSeats("0:Human:2", {{0, 1}}).empty());   // a player gone: no seat for them
}

KT1_CASE("START-COMMON-SEAT-SPOT", "a further player starts at their own spot, else the free one nearest their army, else beside it") {
	const std::vector<Spot> spots{{0, 0}, {1000, 0}, {3000, 0}};
	const std::vector<Spot> taken{{0, 0}};
	KT1_CHECK(SeatSpot(spots, taken, 2, {0, 0}, 1).x == 3000);
	KT1_CHECK(SeatSpot(spots, taken, 0, {0, 0}, 1).x == 1000);
	KT1_CHECK(SeatSpot(spots, taken, -1, {3000, 0}, 1).x == 3000);
	KT1_CHECK(SeatSpot({}, taken, -1, {500, 40}, 2).x == 756);
}
