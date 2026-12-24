/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core cases of a common army's seats (Core/MatchStart/Seats.h): lua.nx2 lua/simInit.lua:479-538.

#include "Game/KT1/Core/HudMarks/Marks.h"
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

KT1_CASE("START-COMMON-SEAT-LAYOUT", "PARITY:lua.nx2 lua/simInit.lua:479-538: a further player has a start of their own: the chosen spot when fixed, a drawn one when random") {
	const std::vector<int32_t> teams{0, 1};
	const std::vector<Seat> seats{{0, "", 2}};
	const std::vector<Point> listed{{0, 0}, {1000, 0}, {3000, 0}}, starts{{0, 0}, {1000, 0}};
	Spec fixed;
	fixed.mode = "fixed";
	fixed.points = listed;
	fixed.alliances = {0, 1};
	AddSeats(fixed, teams, seats, starts);
	const Layout l = Assign(fixed);
	KT1_CHECK(fixed.armies.size() == 3 && fixed.alliances[2] == 0);
	KT1_CHECK(l.pointOf[0] == 1 && l.pointOf[1] == 2 && l.pointOf[2] == 3);

	bool moved = false;
	for (int seed = 1; seed <= 20; ++seed) {
		Spec random;
		random.mode = "random";
		random.points = listed;
		random.alliances = {0, 1};
		random.seed = static_cast<float>(seed);
		AddSeats(random, teams, {{0, "", -1}}, starts);
		const Layout r = Assign(random);
		KT1_CHECK(r.pointOf[0] != r.pointOf[2] && r.pointOf[1] != r.pointOf[2] && r.pointOf[2] >= 1);
		moved = moved || r.pointOf[2] != 3;
	}
	KT1_CHECK(moved);

	Spec bare;   // a map that lists no spot
	bare.mode = "fixed";
	AddSeats(bare, teams, seats, starts);
	KT1_CHECK(bare.points.size() == 3 && bare.points[2].x == SEAT_GAP && bare.preferred.empty());
}

KT1_CASE("START-COMMON-SEAT-MARKS", "PARITY:lua.nx2 lua/ui/game/worldview.lua:128-148: each player's start has its own plaque, in the army's colour") {
	namespace H = KT1::Core::HudMarks;
	const H::StartMark first{3, 10, 0, 20, "One", {1, 0, 0}, true};
	const auto marks = H::FurtherMarks(first, {{{100, 1, 200}, "Two", false}, {{300, 0, 400}, "", true}});
	KT1_CHECK(marks.size() == 2 && marks[0].team == 3 && marks[0].name == "Two" && marks[0].x == 100 && marks[0].z == 200);
	KT1_CHECK(!marks[0].hasIcon && marks[0].rgb[0] == 1 && marks[1].name == "One");
}
