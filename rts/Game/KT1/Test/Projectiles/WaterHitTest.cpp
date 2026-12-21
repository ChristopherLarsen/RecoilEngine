/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core tests: the water hit of an effect layer (NEXT row projfx-water-generic).

#include "Game/KT1/Core/Projectiles/WaterHit.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Projectiles;

KT1_CASE("WATER-HIT-OPEN", "a shot that ends on open water shows the splash; one that strikes a ship at the waterline shows the land set") {
	const WaterHit open = WaterHitOf(true, false, false);
	KT1_CHECK(open.open && !open.struck && !open.underOpen && !open.underStruck);
	const WaterHit ship = WaterHitOf(true, false, true);
	KT1_CHECK(!ship.open && ship.struck && !ship.underOpen && !ship.underStruck);
}

KT1_CASE("WATER-HIT-UNDER", "under water the two are told apart the same way, and no surface layer shows") {
	const WaterHit miss = WaterHitOf(false, true, false);
	KT1_CHECK(!miss.open && !miss.struck && miss.underOpen && !miss.underStruck);
	const WaterHit sub = WaterHitOf(false, true, true);
	KT1_CHECK(!sub.open && !sub.struck && !sub.underOpen && sub.underStruck);
}

KT1_CASE("WATER-HIT-LAND", "on land and in the air no water layer shows, struck or not") {
	for (const bool struck : {false, true}) {
		const WaterHit land = WaterHitOf(false, false, struck);
		KT1_CHECK(!land.open && !land.struck && !land.underOpen && !land.underStruck);
	}
}
