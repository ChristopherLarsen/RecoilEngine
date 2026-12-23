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
