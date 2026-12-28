/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/Move/TrafficChecks.h"
#include <cmath>

KT1_CASE("PATHPROBE-CROSSING","lazy crossing window preserves strict distance and endpoint tests") {
	using KT1::Core::Move::ReachableCrossing;
	for (float need : {2.f, 8.f, 19.f, 66.f}) {
		for (float look : {0.f, 1.f, 16.f, 32.f}) {
			for (float a : {0.f, need, std::nextafter(need, 1000.f), need+look,
					std::nextafter(need+look,1000.f), need+look+1.f}) {
				const float room = a-need;
				for (float b : {-need-1.f, -need, std::nextafter(-need,0.f), 0.f, 1.f, 24.f}) {
					for (float x : {0.f, std::nextafter(a,0.f), a, a+1.f}) {
						for (float y : {0.f, std::nextafter(b,0.f), b, b+1.f}) {
							const bool reject = (x < a || y < b) || (room <= 0.f || room > look || b <= -need);
							int calls = 0;
							const bool pass = ReachableCrossing(room, look, need, a, b,
								[&]{ ++calls; return x; }, [&]{ ++calls; return y; });
							KT1_CHECK(pass == !reject);
							if (room <= 0.f || room > look || b <= -need) KT1_CHECK(calls == 0);
						}
					}
				}
			}
		}
	}
}

KT1_CASE("MOVE-LANDED-AIR","DS-000151: a landed aircraft is ignored by ground movers; ground units still meet") {
	using KT1::Core::Move::AircraftIgnoredByGround;
	KT1_CHECK(AircraftIgnoredByGround(true, true));
	KT1_CHECK(!AircraftIgnoredByGround(true, false));   // a ground unit in its place
	KT1_CHECK(!AircraftIgnoredByGround(false, true));   // aircraft against aircraft: their own rules
}

KT1_CASE("MOVE-GAP-STANDER", "PTH-008 R5: a unit standing in a structure gap closes its queue; one beside or 12 cells before it does not") {
	// one wall deep (half 8), a tank mover and a standing tank of half 8
	KT1_CHECK(KT1::Core::Move::StandsInGap(0, 0, 8, 8, 8));
	KT1_CHECK(KT1::Core::Move::StandsInGap(-15, 0, 8, 8, 8));
	KT1_CHECK(!KT1::Core::Move::StandsInGap(16, 0, 8, 8, 8));
	KT1_CHECK(KT1::Core::Move::StandsInGap(0, -15, 8, 8, 8));
	KT1_CHECK(!KT1::Core::Move::StandsInGap(0, 16, 8, 8, 8));
	// PTH-009: the idle engineers in the gap's line, 12 cells from its centre, leave the group's queue as it is
	KT1_CHECK(!KT1::Core::Move::StandsInGap(-96, 0, 40, 8, 8));
}

KT1_CASE("MOVE-HEAD-ON", "MO3: of one army the lower one steps aside and the other brakes; another army's mover is always given way to (CAiSteeringImpl.cpp:376-398, 568-582)") {
	using KT1::Core::Move::HeadOn;
	using KT1::Core::Move::HeadOnPart;
	KT1_CHECK(HeadOnPart(true, false, false, false) == HeadOn::Aside);
	KT1_CHECK(HeadOnPart(true, true, false, false) == HeadOn::Brake);
	KT1_CHECK(HeadOnPart(true, true, true, false) == HeadOn::Keep);    // mates of one formation
	KT1_CHECK(HeadOnPart(true, true, false, true) == HeadOn::Keep);    // a giant for a tank
	KT1_CHECK(HeadOnPart(false, true, false, false) == HeadOn::Aside); // an ally's or an enemy's, whatever the rank
	KT1_CHECK(HeadOnPart(false, false, false, true) == HeadOn::Aside);
	KT1_CHECK(HeadOnPart(true, true, false, false, true) == HeadOn::Aside);   // ORD-004-R: a patrol turning at its point, nobody brakes
	KT1_CHECK(HeadOnPart(true, true, true, false, true) == HeadOn::Aside);
}

KT1_CASE("MOVE-HEAD-ON-ROOM", "PTH-002-E: where the wide step beside the other does not fit, both take the short one and nobody brakes") {
	using namespace KT1::Core::Move;
	KT1_CHECK(HeadOnStepOf(HeadOn::Aside, true) == HeadOnStep::Wide);
	KT1_CHECK(HeadOnStepOf(HeadOn::Brake, true) == HeadOnStep::None);
	KT1_CHECK(HeadOnStepOf(HeadOn::Aside, false) == HeadOnStep::Short);
	KT1_CHECK(HeadOnStepOf(HeadOn::Brake, false) == HeadOnStep::Short);
	KT1_CHECK(HeadOnStepOf(HeadOn::Keep, true) == HeadOnStep::None);
	KT1_CHECK(HeadOnStepOf(HeadOn::Keep, false) == HeadOnStep::None);
}

KT1_CASE("MOVE-PLANS-AGAIN", "PTH-002-G: a unit held in the gap ahead is planned round when it comes near, not at every look") {
	using KT1::Core::Move::PlansAgain;
	KT1_CHECK(!PlansAgain(-1, -1, 500, 0, 90));      // nothing stands on the way
	KT1_CHECK(PlansAgain(7, -1, 500, 0, 90));
	KT1_CHECK(!PlansAgain(7, 7, 521, 500, 90));
	KT1_CHECK(PlansAgain(7, 7, 590, 500, 90));
	KT1_CHECK(PlansAgain(8, 7, 521, 500, 90));       // another one
}

KT1_CASE("MOVE-OTHER-START", "PTH-002-G: a gap as wide as the unit is found from any square, though the search tests every second one") {
	using namespace KT1::Core::Move;
	// a 2 x 2 unit fits a 2-square gap only with its middle on row 7 (the gap at cell 3); it stands at row 18.98, so its search tests even rows
	const auto Finds = [](int startRow) { return (startRow - 7) % 2 == 0; };
	KT1_CHECK(!Finds(18));
	KT1_CHECK(Finds(OtherStart(47.0f, 18.98f, 0).z));
	// the three starts and the unit's own square cover all four sets of squares, each one square off at most
	bool seen[2][2] = {};
	seen[47 % 2][18 % 2] = true;
	for (int i = 0; i < 3; i++) {
		const OtherSquare o = OtherStart(47.2f, 18.98f, i);
		KT1_CHECK(o.x >= 46 && o.x <= 48 && o.z >= 17 && o.z <= 19);
		seen[o.x % 2][o.z % 2] = true;
	}
	KT1_CHECK(seen[0][0] && seen[0][1] && seen[1][0] && seen[1][1]);
	KT1_CHECK(OtherStart(47.2f, 18.98f, 2).x == 46 && OtherStart(47.2f, 18.98f, 2).z == 19);   // the nearer side
	KT1_CHECK(OtherStart(0.2f, 0.2f, 2).x == 1 && OtherStart(0.2f, 0.2f, 2).z == 1);           // never off the map
	KT1_CHECK(TriesOtherStart(false, false, 300, 8000));
	KT1_CHECK(!TriesOtherStart(true, false, 300, 8000));
	KT1_CHECK(!TriesOtherStart(false, true, 0, 8000));
	KT1_CHECK(!TriesOtherStart(false, false, 8000, 8000));    // too far, not shut in
}

KT1_CASE("MOVE-OTHER-START-STANDER", "MO3a WORKER-ROUND: a way through a standing unit is worth a look from the rows the search stepped over") {
	using namespace KT1::Core::Move;
	// L22080: a tank at row 256, an engineer in the gap on row 256, the other gap on row 263. One step is two squares and costs 1
	const float through = 14.0f + 100.0f, round = 14.0f + 6.0f;
	KT1_CHECK(ThroughStander(through, 0.01f) && !ThroughStander(round, 0.01f));
	KT1_CHECK((263 - 256) % 2 != 0 && (263 - OtherStart(245.4f, 256.5f, 0).z) % 2 == 0);
	KT1_CHECK(WayRoundStander(round, through, 0.01f));
	KT1_CHECK(!WayRoundStander(through - 1.0f, through, 0.01f));   // the only way: through it from there too
	KT1_CHECK(WayRoundStander(through, through + 100.0f, 0.01f));  // one in the way instead of two
	// PTH-008-E2: 37 squares to go; round the end of the wall 24 squares off the line, or past the tank in the gap
	KT1_CHECK(LongerWay(28.0f, 18.5f));                            // worth another start
	KT1_CHECK(!LongerWay(19.4f, 18.5f));                           // one square aside in the open: no more searches
	KT1_CHECK(LongerWay(28.0f, 19.4f) && !LongerWay(28.0f, 27.3f));  // the way past the tank is taken, the same way from a square on is not
	KT1_CHECK(!ThroughStander(500.0f, 1.0f));                      // a class that does not mind them
}

KT1_CASE("MOVE-NEXT-OBSTACLE", "PTH-004-F: a second standing unit further on is passed on its own side, one of the same crowd on the side already taken") {
	using namespace KT1::Core::Move;
	KT1_CHECK(NextObstacle(1464.0f - 1416.0f, 1224.0f - 1192.0f, 16.0f, 16.0f));   // L21953: past the first on the right, the second on the left
	KT1_CHECK(!NextObstacle(0.0f, 0.0f, 16.0f, 16.0f));                            // the same one
	KT1_CHECK(!NextObstacle(20.0f, 24.0f, 16.0f, 16.0f));                          // 8 between them: no way through
	KT1_CHECK(NextObstacle(0.0f, -32.0f, 16.0f, 16.0f) && !NextObstacle(0.0f, -31.0f, 16.0f, 16.0f));
}

KT1_CASE("MOVE-ALONG-ROUTE", "PTH-009-B, C: a tank from beside a gap finds it along its path, further on than its next two points") {
	using namespace KT1::Core::Move;
	// L22135: unit 13931 at (1566, 1243); the gap's passage starts at x 1640, z 1208 to 1232
	const AimPoint route[] = {{1608.0f, 1232.0f}, {1608.0f, 1216.0f}, {1624.0f, 1216.0f}, {1640.0f, 1216.0f}, {1656.0f, 1216.0f}, {2000.0f, 1216.0f}};
	const auto Point = [&](int i) { return route[i]; };
	const auto InGap = [](AimPoint p) { return p.x >= 1640.0f && p.x <= 1664.0f && p.z > 1208.0f && p.z < 1232.0f; };
	const AimPoint pos{1566.0f, 1243.0f};
	KT1_CHECK(AlongRoute(6, pos, Point, 8.0f, 120.0f, InGap));
	KT1_CHECK(!AlongRoute(2, pos, Point, 8.0f, 120.0f, InGap));   // its next two points alone
	KT1_CHECK(!AlongRoute(6, pos, Point, 8.0f, 60.0f, InGap));    // too far ahead
	KT1_CHECK(!AlongRoute(0, pos, Point, 8.0f, 120.0f, InGap));
	// PTH-002-A: the wall from 1504 to 1520, a tank 16 wide: wherever its way crosses it, the gap's place is 1512
	for (float x = 1497.3f; x < 1527.0f; x += 1.7f)
		KT1_CHECK_EQ(GapMiddle(x, 32.0f, [x](float d) { return x + d > 1496.01f && x + d < 1527.99f; }), 1512.0f);
	KT1_CHECK_EQ(GapMiddle(1192.3f, 16.0f, [](float) { return false; }), 1192.0f);   // no play across it
	// PTH-CORNER: a tank 32 wide. Its place across an opening from 0: up to 32 where two fit (64 wide), wherever on its way it looks
	const auto Abreast = [](float at, float room) { return FitsTwoAbreast(PlayInGap(32.0f, [&](float d) { return at + d > -0.01f && at + d < room + 0.01f; }), 32.0f); };
	for (float x = 0.3f; x < 32.0f; x += 1.7f)
		KT1_CHECK(Abreast(x, 32.0f));
	KT1_CHECK(Abreast(20.0f, 40.0f));                             // 72 wide
	KT1_CHECK(!Abreast(0.0f, 0.0f));                              // its own width (PTH-002-A, PTH-004-A)
	KT1_CHECK(!Abreast(7.3f, 16.0f) && !Abreast(3.0f, 24.0f));    // 48 (PTH-001-C) and 56 wide: one at a time
	KT1_CHECK(!FitsTwoAbreast({}, 8.0f) && FitsTwoAbreast({-3.0f, 4.0f}, 8.0f));   // a unit of one square
	KT1_CHECK(LagsBehind(52.0f, 40.0f) && !LagsBehind(8.0f, 40.0f) && LagsBehind(8.0f, -2.0f));
	int places = 0;
	const AimPoint doubled[] = {{0.0f, 0.0f}, {0.0f, 0.0f}, {12.0f, 0.0f}, {12.0f, 100.0f}};
	AlongRoute(4, AimPoint{0.0f, 0.0f}, [&](int i) { return doubled[i]; }, 8.0f, 40.0f, [&](AimPoint) { places++; return false; });
	KT1_CHECK(places == 5);                                       // every 8 of 40, round the corner too, points on top of one another passed
}

KT1_CASE("MOVE-STANDS-ON-SQUARES", "PTH-008-E3: a unit across two squares closes both, one in the middle of a square only that one") {
	using namespace KT1::Core::Move;
	// L22138: the gap is rows 254 and 255, the tank stands at 255.0, one square wide
	KT1_CHECK(StandsOnSquares(255.0f, 0.5f, 254, 254));
	KT1_CHECK(StandsOnSquares(255.0f, 0.5f, 255, 255));
	KT1_CHECK(!StandsOnSquares(255.0f, 0.5f, 253, 253));
	KT1_CHECK(!StandsOnSquares(255.0f, 0.5f, 256, 256));
	KT1_CHECK(!StandsOnSquares(254.5f, 0.5f, 255, 255));   // in the middle of a square: the next is free
	KT1_CHECK(!StandsOnSquares(254.5f, 0.5f, 253, 253));
	KT1_CHECK(StandsOnSquares(254.5f, 0.5f, 254, 254));
	KT1_CHECK(StandsOnSquares(255.0f, 0.5f, 252, 254));    // a wider mover beside it
}

KT1_CASE("MOVE-NEARER-IN-QUEUE", "PTH-002-A, PTH-004-A: of two at a gap one unit wide exactly one waits") {
	using namespace KT1::Core::Move;
	// L22140: units 7270 at (1490, 1173) and 20070 at (1483, 1208), the gap at (1496, 1192): each went on
	const float a = 19.9f, b = 20.6f;
	KT1_CHECK(NearerInQueue(a, 7270, b, 20070));
	KT1_CHECK(!NearerInQueue(b, 20070, a, 7270));
	KT1_CHECK(NearerInQueue(a, 7270, a, 20070));
	KT1_CHECK(!NearerInQueue(a, 20070, a, 7270));
}

KT1_CASE("MOVE-OFF-WALL", "PTH-009-D: a tank refused at the corner of a gap's mouth goes across to the gap's line, not on into the wall") {
	using namespace KT1::Core::Move;
	// L21434: walls west of x 1652 but for the gap z 1208..1232; a 16 x 16 tank at (1656, 1207.5) aimed at its goal far behind the wall
	const auto Free = [](float x, float z) { return x >= 1656.0f || (z >= 1216.0f && z <= 1224.0f); };
	const auto Fits = [&](AimPoint a, AimPoint b) {
		for (int i = 1; i <= 100; i++) {
			if (!Free(a.x + (b.x - a.x) * i * 0.01f, a.z + (b.z - a.z) * i * 0.01f))
				return false;
		}
		return true;
	};
	const AimPoint pos{1656.0f, 1207.5f}, goal{1318.0f, 1220.0f}, gap{1656.0f, 1220.0f};
	AimPoint to = OffWallAim(pos, goal, goal, &gap, Fits);
	KT1_CHECK(to.x == 1656.0f && to.z == 1220.0f);
	to = OffWallAim(pos, goal, goal, nullptr, Fits);                          // not at a gap it knows: the axis that is open
	KT1_CHECK(to.x == 1656.0f && to.z == 1220.0f);
	to = OffWallAim({1656.0f, 1220.0f}, goal, goal, &gap, Fits);              // on the line: straight on
	KT1_CHECK(to.x == goal.x && to.z == goal.z);
	// a wall across the way and nothing open: the queue's or traffic rule's aim is kept, not the plain waypoint (PTH-002-B, PTH-006-E)
	to = OffWallAim({1656.0f, 1100.0f}, {1318.0f, 1100.0f}, {1640.0f, 1104.0f}, nullptr, Fits);
	KT1_CHECK(to.x == 1640.0f && to.z == 1104.0f);
}

KT1_CASE("MOVE-GAP-OPPOSED", "PTH-002-B: a unit at a terrain gap waits for a mover on its way through from the other side, not for one that stands") {
	using KT1::Core::Move::GapOpposed;
	KT1_CHECK(GapOpposed(true, -1.0f, 0.0f, 16.0f, false, 0, 30));
	KT1_CHECK(GapOpposed(true, -1.0f, 64.0f, 16.0f, false, 30, 30));     // its gap point a square off, the last headway a second ago
	KT1_CHECK(GapOpposed(true, -1.0f, 0.0f, 16.0f, true, 500, 30));      // held in a queue that moves
	KT1_CHECK(!GapOpposed(true, -1.0f, 0.0f, 16.0f, false, 31, 30));     // nose to nose: neither gets nearer
	KT1_CHECK(!GapOpposed(false, -1.0f, 0.0f, 16.0f, false, 0, 30));     // no order: a standing unit
	KT1_CHECK(!GapOpposed(true, 1.0f, 0.0f, 16.0f, false, 0, 30));       // the same way: the queue's
	KT1_CHECK(!GapOpposed(true, 0.0f, 0.0f, 16.0f, false, 0, 30));       // across
	KT1_CHECK(!GapOpposed(true, -1.0f, 256.0f, 16.0f, false, 0, 30));    // another gap
}

KT1_CASE("MOVE-GAP-TURNS", "PTH-002-B: two groups at a gap one unit wide take turns, and never both go or both wait") {
	using namespace KT1::Core::Move;
	const GapSide none, first{false, true, 100, 7}, second{false, true, 120, 3};
	KT1_CHECK(!WaitsItsTurn(first, none, 200, 90));                      // nobody the other way
	KT1_CHECK(!WaitsItsTurn(first, second, 200, 90));                    // came first
	KT1_CHECK(WaitsItsTurn(second, first, 200, 90));
	const GapSide inside{true, true, 100, 7};
	KT1_CHECK(WaitsItsTurn(second, inside, 200, 90));                    // someone comes through
	KT1_CHECK(!WaitsItsTurn(inside, second, 210, 90));                   // the next one follows him
	KT1_CHECK(WaitsItsTurn(inside, second, 211, 90));                    // until the others have waited a turn
	const GapSide out{true, false, 0, 0};
	KT1_CHECK(WaitsItsTurn(second, out, 200, 90));                       // the last of them, on his way out
	const GapSide a{false, true, 100, 3}, b{false, true, 100, 7};        // the same frame: the lower id
	KT1_CHECK(!WaitsItsTurn(a, b, 500, 90) && WaitsItsTurn(b, a, 500, 90));
}

KT1_CASE("MOVE-GAP-ASIDE", "PTH-002-B: who waits for the other side at a gap stands beside the lane, and is not inside the gap for them") {
	using namespace KT1::Core::Move;
	const float w = 16.0f, hold = 40.0f, far = 1000.0f;
	const GapStand first = StandBeside(40.0f, 1.0f, w, hold, far);       // on the lane, at the hold: straight aside
	KT1_CHECK(first.along == 40.0f && first.across == 20.0f);
	KT1_CHECK(StandBeside(40.0f, -1.0f, w, hold, far).across == -20.0f); // on the side it is on
	const GapStand coming = StandBeside(200.0f, 0.0f, w, hold, far);
	KT1_CHECK(coming.along == 160.0f && coming.across == 20.0f);         // from afar: aside on its way
	const GapStand beside = StandBeside(100.0f, 25.0f, w, hold, far);
	KT1_CHECK(beside.along == 40.0f && beside.across == 25.0f);          // off the lane: on to the hold
	KT1_CHECK(StandBeside(100.0f, 25.0f, w, hold, 10.0f).along == 90.0f);   // no nearer than the queue lets it
	KT1_CHECK(StandBeside(100.0f, 0.0f, w, hold, -5.0f).along == 100.0f);   // no room ahead: aside all the same
	KT1_CHECK(StandBeside(24.0f, 0.0f, w, hold, far).along == 24.0f);       // past the hold: never back
	KT1_CHECK(StandBeside(100.0f, 90.0f, w, hold, far).across == 32.0f);
	// a unit beside a lane 16 wide leaves it free
	KT1_CHECK(first.across - w * 0.5f > w * 0.5f);
	KT1_CHECK(CountsInside(30.0f, 0.0f, w, 2.0f, false) && !CountsInside(30.0f, 0.0f, w, 2.0f, true) && CountsInside(20.0f, 0.0f, w, 2.0f, true));
	KT1_CHECK(Committed(20.0f, 8.0f, w) && Committed(-10.0f, -8.0f, w) && !Committed(20.0f, 9.0f, w) && !Committed(21.0f, 0.0f, w));
	// against the wall beside the gap: not inside it, waiting or not
	KT1_CHECK(!CountsInside(16.0f, -27.7f, w, 2.0f, true) && !CountsInside(16.0f, -27.7f, w, 2.0f, false) && !CountsInside(16.0f, 20.0f, w, 2.0f, false));
}

KT1_CASE("MOVE-GAP-FLOW", "PTH-002-B: contested passage starts at the mouth and ends before the next direction enters") {
	using namespace KT1::Core::Move;
	GapSide left{true, true, 100, 7}, right{false, true, 110, 3};
	constexpr int turn = 90;
	// Both fronts queued long ago. A follower still gets room to follow the first mover.
	left.served = PassageStart(left, right, 400);
	KT1_CHECK(left.served == 400 && !WaitsItsTurn(left, right, 401, turn));
	KT1_CHECK(WaitsItsTurn(right, left, 401, turn));
	left.id = 8;
	left.since = 120;
	KT1_CHECK(PassageStart(left, right, 492) == 400);
	KT1_CHECK(WaitsItsTurn(left, right, 491, turn));
	KT1_CHECK(!WaitsBeside(left, right, true, false, 491, turn));
	left.inside = false;
	// A younger right queue gets the next opening even when the left head predates it.
	right.since = 150;
	KT1_CHECK(WaitsItsTurn(left, right, 495, turn) && !WaitsItsTurn(right, left, 495, turn));
	right.inside = true;
	right.served = PassageStart(right, left, 496);
	KT1_CHECK(right.served == 496 && !WaitsItsTurn(right, left, 497, turn));
	KT1_CHECK(WaitsItsTurn(left, right, 497, turn));
	right.inside = false;
	KT1_CHECK(!WaitsItsTurn(left, right, 600, turn) && WaitsItsTurn(right, left, 600, turn));
	KT1_CHECK(!WaitsItsTurn(right, GapSide{}, 600, turn));
}

KT1_CASE("MOVE-GAP-CLEAR", "PTH-002-B: retain ordinary steering until the reverse queue and exit are clear") {
	using namespace KT1::Core::Move;
	KT1_CHECK(!LastGapDirection(-1, false, false, false));
	KT1_CHECK(LastGapDirection(0, false, false, false));
	KT1_CHECK(!LastGapDirection(100, true, false, false));
	KT1_CHECK(!LastGapDirection(100, false, true, false));
	KT1_CHECK(!LastGapDirection(100, false, false, true));
	KT1_CHECK(LastGapDirection(100, false, false, false));
}

KT1_CASE("MOVE-GAP-ALIGN", "PTH-002-B: align the free head at an impassable corner only if both legs fit") {
	using namespace KT1::Core::Move;
	// In the leader's frame, center is at zero and the wall face is one footprint away.
	const AimPoint pos{16.0f, -4.48f}, aligned{16.0f, 0.0f}, center{0.0f, 0.0f};
	for (int mask = 0; mask < 8; ++mask) {
		const auto fits = [&](AimPoint a, AimPoint b) {
			const int bit = (a.z == 0.0f)? 4: (b.x == 0.0f)? 1: 2;
			return (mask & bit) != 0;
		};
		KT1_CHECK(AlignAtMouth(pos, aligned, center, fits) == (mask == 6));
	}
}

KT1_CASE("MOVE-GAP-BATCH", "PTH-002-B: an occupied direction may admit followers but cannot reserve a vacant gap") {
	using namespace KT1::Core::Move;
	for (const int rate: {10, 30}) {
		const int turn = rate * 3;
		GapSide a{true, true, 50, 1}, b{false, true, 80, 2};
		KT1_CHECK(PassageWindow(a, b, turn) == turn);
		a.served = PassageStart(a, b, 200);
		const int end = 200 + 2 * turn;
		KT1_CHECK(!WaitsItsTurn(a, b, end, PassageWindow(a, b, turn)));
		KT1_CHECK(WaitsItsTurn(a, b, end + 1, PassageWindow(a, b, turn)));
		KT1_CHECK(WaitsItsTurn(b, a, end, PassageWindow(b, a, turn)));
		KT1_CHECK(PassageStart(a, b, end + 1) == 200);
		KT1_CHECK(PassageWindow(a, GapSide{}, turn) == turn);
		// An early vacancy gives the other direction its turn immediately.
		a.inside = false;
		KT1_CHECK(PassageWindow(a, b, turn) == turn);
		KT1_CHECK(WaitsItsTurn(a, b, 201, turn) && !WaitsItsTurn(b, a, 201, turn));
		b.inside = true;
		b.served = PassageStart(b, a, 202);
		KT1_CHECK(PassageWindow(b, a, turn) == 2 * turn);
		a.inside = true;
		KT1_CHECK(PassageWindow(b, a, turn) == turn);
		KT1_CHECK(WaitsItsTurn(b, a, 203, turn));
	}
}

KT1_CASE("MOVE-GAP-TURN-ENDS", "PTH-002-B: with all of both sides beside the lane, one side goes and the other waits (L22903)") {
	using namespace KT1::Core::Move;
	const float w = 16.0f;
	const int frame = 4000, turn = 90;
	// the places at the end of L22903, before the gap's middle and off its line
	const float left[5][2] = {{16.0f, -27.7f}, {40.3f, -17.0f}, {34.1f, -37.0f}, {23.8f, 20.6f}, {41.6f, 33.9f}};
	const float right[5][2] = {{26.6f, 33.3f}, {44.8f, 17.1f}, {46.2f, -23.4f}, {65.1f, -23.5f}, {26.6f, -30.9f}};
	GapSide l{false, true, 1000, 6}, r{false, true, 1100, 20};
	for (int i = 0; i < 5; i++) {
		l.inside |= CountsInside(left[i][0], left[i][1], w, 2.0f, true);
		r.inside |= CountsInside(right[i][0], right[i][1], w, 2.0f, true);
	}
	KT1_CHECK(!l.inside && !r.inside);
	KT1_CHECK(!WaitsBeside(l, r, false, false, frame, turn) && WaitsBeside(r, l, false, false, frame, turn));
	// 00a050c325 on the Mac, seed 1: one held on the lane behind one flush with the wall is not inside, and is nearer than that one
	KT1_CHECK(!CountsInside(28.2f, 10.4f, w, 2.0f, true) && CountsInside(28.2f, 10.4f, w, 2.0f, false));
	KT1_CHECK(MouthWay(28.2f, 10.4f) < MouthWay(16.0f, -22.1f));
	// one on its way in goes on though the others have waited longer than a turn; those behind it do not
	l.inside = true;
	KT1_CHECK(!WaitsBeside(l, r, false, true, frame, turn) && WaitsBeside(l, r, false, false, frame, turn));
	// it stops only for one that is inside, and not at all once committed
	r.inside = true;
	KT1_CHECK(WaitsBeside(l, r, false, true, frame, turn) && !WaitsBeside(l, r, true, true, frame, turn));
}

KT1_CASE("MOVE-TWO-WIDE", "PTH-002 R4: an opening for two side by side is one to take turns at while a group comes the other way") {
	using namespace KT1::Core::Move;
	// places for the middle of a unit 8 wide, from 0: 8 more elmos of room for each further unit beside it
	const auto two = [](float at, float room, float w) { return FitsTwoOnly(PlayInGap(w * 2.0f, [&](float d) { return at + d > -0.01f && at + d < room + 0.01f; }), w); };
	for (float x = 0.0f; x <= 8.0f; x += 1.0f)
		KT1_CHECK(two(x, 8.0f, 8.0f));                          // t1_land_tank_a in PTH-002-B's gap, 16 wide, from any place in it
	KT1_CHECK(!two(0.0f, 0.0f, 16.0f));                         // pth_m1 there: one at a time, as before
	for (float x = 0.0f; x <= 16.0f; x += 1.0f)
		KT1_CHECK(!two(x, 16.0f, 8.0f));                        // three fit
	KT1_CHECK(!TurnsAbreast(10, 0) && !TurnsAbreast(1, 1));   // nobody comes, or one against one: beside each other
	KT1_CHECK(TurnsAbreast(2, 1) && TurnsAbreast(1, 2) && TurnsAbreast(10, 10));
}

KT1_CASE("MOVE-MEETS-AHEAD", "MO3: two that come at each other see it two seconds of both ways off, unless one stops before they meet") {
	using namespace KT1::Core::Move;
	const float v = 27.2f;   // a T1 tank, elmos a second
	KT1_CHECK(MeetsAhead(96.0f, v, v, 300.0f, 300.0f));      // five footprints were 40
	KT1_CHECK(MeetsAhead(108.0f, v, v, 300.0f, 300.0f));
	KT1_CHECK(!MeetsAhead(109.0f, v, v, 300.0f, 300.0f));
	KT1_CHECK(!MeetsAhead(-1.0f, v, v, 300.0f, 300.0f));     // past each other
	KT1_CHECK(!MeetsAhead(96.0f, v, v, 47.0f, 300.0f));      // this one arrives first
	KT1_CHECK(!MeetsAhead(96.0f, v, v, 300.0f, 47.0f));      // the other does
	KT1_CHECK(!MeetsAhead(60.0f, v, 0.0f, 300.0f, 1.0f));    // 2 s of its own way are 54
}

KT1_CASE("MOVE-LANE-POINT", "PTH-002-E: a lane a few degrees off the corridor keeps its point beside the wall, not in it") {
	using namespace KT1::Core::Move;
	// seed 6, u4 at f=8112: the lane at z 1176.6, its point 40 on along (0.99, -0.13) at 1171.4; the middle of the tank fits from 1176 to 1208
	const auto free = [](float z) { return z >= 1176.0f && z <= 1208.0f; };
	float off = 9.0f;
	KT1_CHECK(LanePoint(8.0f, [&](float d) { return free(1171.41f + d * 0.99f); }, off));
	KT1_CHECK_EQ(off, 5.0f);
	KT1_CHECK(LanePoint(8.0f, [&](float d) { return free(1212.6f + d * 0.99f); }, off) && off == -5.0f);   // the other wall
	KT1_CHECK(LanePoint(8.0f, [&](float d) { return free(1180.0f + d); }, off) && off == 0.0f);            // free: as it was
	off = 9.0f;
	KT1_CHECK(!LanePoint(8.0f, [&](float d) { return free(1160.0f + d); }, off) && off == 9.0f);
	KT1_CHECK(!LanePoint(0.0f, [&](float d) { return free(1171.41f + d); }, off));                         // the switch off
}

KT1_CASE("MOVE-REST-LINE", "PTH-002-E: a unit at rest judges oncoming traffic by its way, whichever way its body has turned") {
	using namespace KT1::Core::Move;
	float x = 9.0f, z = 9.0f;
	KT1_CHECK(RestLine(false, 30.0f, 40.0f, x, z));
	KT1_CHECK(x > 0.599f && x < 0.601f && z > 0.799f && z < 0.801f);
	x = 9.0f, z = 9.0f;
	KT1_CHECK(!RestLine(true, 30.0f, 40.0f, x, z) && x == 9.0f && z == 9.0f);   // one that moves: by its movement, as before
	KT1_CHECK(!RestLine(false, 0.5f, 0.5f, x, z) && x == 9.0f && z == 9.0f);    // on its point: there is no way
}

KT1_CASE("MOVE-WAY-IN", "PTH-002-A: a tank beside a gap turns in to it before the wall, not at the point behind the wall (L22929)") {
	using namespace KT1::Core::Move;
	// L22929, tank 1 at f=636, in cells: the wall is x 30 to 31, the gap z 10 to 11, the tank half a cell wide
	const float px = 28.56f, pz = 9.60f, tx = 31.25f, tz = 10.75f;
	const auto stands = [](float x, float z) { return x + 0.25f <= 30.0f || x - 0.25f >= 31.0f || (z >= 10.25f && z <= 10.75f); };
	const auto open = [&](float ax, float az, float bx, float bz) {
		for (int i = 0; i <= 200; i++) {
			if (!stands(ax + (bx - ax) * float(i) / 200.0f, az + (bz - az) * float(i) / 200.0f))
				return false;
		}
		return true;
	};
	KT1_CHECK(!open(px, pz, tx, tz));
	const int steps = 12, sides = 6;
	const auto x = [&](int w, int n, int o) { return px + (tx - px) * (w == 0? 1.0f - float(n) / float(steps): float(o) / float(sides)); };
	const auto z = [&](int w, int n, int o) { return pz + (tz - pz) * (w == 0? float(o) / float(sides): 1.0f - float(n) / float(steps)); };
	int way = -1, k = -1, m = -1;
	KT1_CHECK(WayIn(steps, sides, 0, [&](int w, int o) { return open(x(w, steps, o), z(w, steps, o), x(w, 0, o), z(w, 0, o)) && open(x(w, 0, o), z(w, 0, o), tx, tz); },
		[&](int w, int n, int o) { return open(px, pz, x(w, n, o), z(w, n, o)); }, way, k, m));
	KT1_CHECK(way == 0 && x(way, k, m) > px + 0.5f && x(way, k, m) < tx);   // ahead of the tank
	KT1_CHECK(m == 4 && z(way, k, m) >= 10.25f && z(way, k, m) < 10.5f);     // on its own side of the gap
	KT1_CHECK(!WayIn(steps, sides, 0, [](int, int) { return true; }, [](int, int, int) { return false; }, way, k, m));
}

KT1_CASE("MOVE-CORRIDOR-LANES", "PTH-002-E: two groups in a corridor two abreast take opposite walls") {
	using namespace KT1::Core::Move;
	KT1_CHECK(LanesFit(32.0f, 16.0f));       // three wide
	KT1_CHECK(LanesFit(16.0f, 16.0f));       // two wide
	KT1_CHECK(!LanesFit(12.0f, 16.0f));      // one at a time
	KT1_CHECK(!LanesFit(36.0f, 16.0f));      // room for the wide step
	// eastbound at z 170, westbound at z 175: right is +z for the first, -z for the second; both see the others 5 to the right
	const float east = 170.0f, west = 175.0f;
	const int e = LaneSide(west - east), o = LaneSide(-(east - west));
	KT1_CHECK(e == -1 && o == -1);           // left of its own way each: north and south
	KT1_CHECK(LaneSide(0.0f) == 1 && LaneSide(-5.0f) == 1);
}

KT1_CASE("MOVE-GAP-REACH", "PTH-004-A: the queue at a gap in the terrain starts eight widths before it, never under five squares nor over 32") {
	using KT1::Core::Move::GapQueueReach;
	KT1_CHECK(GapQueueReach(16.0f, 8.0f) == 128.0f);
	KT1_CHECK(GapQueueReach(4.0f, 8.0f) == 40.0f);
	KT1_CHECK(GapQueueReach(80.0f, 8.0f) == 256.0f);
}

KT1_CASE("MOVE-GAP-SHUT", "PTH-002-G: at a gap in the terrain that a standing unit keeps shut nobody queues from far off") {
	using KT1::Core::Move::TooFarForShutGap;
	KT1_CHECK(TooFarForShutGap(true, 128.0f, 40.0f));
	KT1_CHECK(!TooFarForShutGap(true, 40.0f, 40.0f));     // near: as before
	KT1_CHECK(!TooFarForShutGap(false, 128.0f, 40.0f));   // open: the queue starts far out
}

KT1_CASE("MOVE-STANDER-WORKS", "a standing unit is in the way of the path search at work as when idle; one under way that is held up is not (faf-re ai/CAiPathFinder.cpp:935-939, sim/COGrid.cpp:1264-1352)") {
	using KT1::Core::Move::StandsInWay;
	KT1_CHECK(StandsInWay(true, false));     // idle
	KT1_CHECK(StandsInWay(false, false));    // an engineer that builds, a tank that shoots
	KT1_CHECK(!StandsInWay(false, true));    // on its way, stopped for a moment
	KT1_CHECK(StandsInWay(true, true));      // no orders, only settling: as before
}

KT1_CASE("MOVE-PLANS-ROUND", "MO2a: only what stands within 4 x the footprint or top speed of the start is planned round (CAiPathNavigator.cpp:1684-1718)") {
	using KT1::Core::Move::PlansRound;
	KT1_CHECK(PlansRound(13, 0, 1, 3.4f));      // a T1 tank, top speed 3.4: 13.6 squares
	KT1_CHECK(!PlansRound(14, 0, 1, 3.4f));
	KT1_CHECK(PlansRound(0, -13, 1, 3.4f) && !PlansRound(10, 10, 1, 3.4f));
	KT1_CHECK(PlansRound(24, 0, 6, 2) && !PlansRound(25, 0, 6, 2));   // a wide slow giant: its footprint counts
}

KT1_CASE("MOVE-STEP-GAP", "a standing unit is met by the search from every start square, between two nodes too (PTH-009-B: a tank on column 179, the engineer on 192)") {
	using namespace KT1::Core::Move;
	KT1_CHECK(StepLeavesGap(2, 0, 1, 1) && StepLeavesGap(0, -2, 1, 1) && StepLeavesGap(-2, 2, 1, 1));
	KT1_CHECK(!StepLeavesGap(2, 2, 2, 2) && !StepLeavesGap(-2, 0, 3, 3));   // wider footprints cover the step

	constexpr int stander = 192;
	for (int start = 179; start <= 182; start++) {
		int met = 0;
		for (int x = start; x < start + 20; x += 2) {
			const int to = x + 2;
			// each at its own square's distance: the node beyond the engineer is out of the range that is planned round, the engineer is not
			met += (to == stander && PlansRound(to - start, 0, 1, 3.4f));
			met += (StepLeavesGap(to - x, 0, 1, 1) && (x + to) / 2 == stander && PlansRound((x + to) / 2 - start, 0, 1, 3.4f));
		}
		KT1_CHECK(met == 1);
	}
	KT1_CHECK(!PlansRound(193 - 179, 0, 1, 3.4f));
}

KT1_CASE("MOVE-GAP-OWN-STAND", "PTH-002-B: who waits beside the lane has a place of its own there, off the lane (L23362)") {
	using namespace KT1::Core::Move;
	const float w = 8.0f, hold = 20.0f, far = 1000.0f;
	// ten come up the lane one after the other: each off the lane, and none on another's place
	GapStand at[10];
	for (int i = 0; i < 10; i++) {
		const float s = 60.0f, across = (i % 3 - 1) * 1.0f;
		const auto taken = [&](float along, float c) {
			for (int k = 0; k < i; k++) {
				if (std::fabs(at[k].along - along) < w && std::fabs(at[k].across - c) < w)
					return true;
			}
			return false;
		};
		const auto fits = [](float, float) { return true; };
		KT1_CHECK(FreeStand(StandBeside(s, across, w, hold, far), s, across, w, taken, fits, at[i]));
		KT1_CHECK(!taken(at[i].along, at[i].across));
		KT1_CHECK(std::fabs(at[i].across) >= w * GAPT_LANE - 0.01f);
	}
	const auto none = [](float, float) { return false; };
	const auto all = [](float, float) { return true; };
	GapStand p;
	// free: the first place itself
	const GapStand first = StandBeside(20.0f, 1.0f, w, hold, far);
	KT1_CHECK(FreeStand(first, 20.0f, 1.0f, w, none, all, p) && p.along == first.along && p.across == first.across);
	// a wall on its side: over the lane to the other; one beside the lane does not cross it
	const auto left = [](float, float c) { return c < 0.0f; };
	KT1_CHECK(FreeStand(first, 20.0f, 1.0f, w, none, left, p) && p.across == -first.across);
	KT1_CHECK(!FreeStand(StandBeside(20.0f, 12.0f, w, hold, far), 20.0f, 12.0f, w, none, left, p));
	KT1_CHECK(!FreeStand(first, 20.0f, 1.0f, w, all, all, p));
}
