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

KT1_CASE("MOVE-PLANS-ROUND", "MO2a: only what stands within 4 x the footprint or top speed of the start is planned round (CAiPathNavigator.cpp:1684-1718)") {
	using KT1::Core::Move::PlansRound;
	KT1_CHECK(PlansRound(13, 0, 1, 3.4f));      // a T1 tank, top speed 3.4: 13.6 squares
	KT1_CHECK(!PlansRound(14, 0, 1, 3.4f));
	KT1_CHECK(PlansRound(0, -13, 1, 3.4f) && !PlansRound(10, 10, 1, 3.4f));
	KT1_CHECK(PlansRound(24, 0, 6, 2) && !PlansRound(25, 0, 6, 2));   // a wide slow giant: its footprint counts
}
