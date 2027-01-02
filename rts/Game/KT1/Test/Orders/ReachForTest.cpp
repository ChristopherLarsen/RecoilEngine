/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders/ReachFor.h, engine-free (DS-000083, N45): which weapon sets where an attack order stops.

#include "../KT1Test.h"

#include <vector>

#include "Game/KT1/Core/Orders/ReachFor.h"
#include "Game/KT1/Core/SubDive/LayerTarget.h"

using namespace KT1::Core;

namespace {
	constexpr unsigned int SURF = 1u << 2, UNDER = 1u << 3, AIR = 1u << 7;
	constexpr float MU = 8;
	struct Gun { float range; unsigned int only; bool water = false, manual = false, off = false, modeOn = true, airOnly = false; };

	// the reach the order closes to; 0: none can take the target
	float Reach(const std::vector<Gun>& guns, unsigned int cat, bool under, unsigned int defCat = 0) {   // defCat: its def's own, where it differs
		const int i = Orders::AttackWeapon(guns, [&](const Gun& g) {
			return !g.manual && !Orders::LeftOut(g.off, g.modeOn, false) && SubDive::LayerAllows(cat, g.only, g.water, false, under)
				&& SubDive::AircraftOnlyAllows(defCat != 0 ? defCat : cat, g.only, AIR, g.airOnly);
		});
		return i < 0 ? 0 : guns[i].range;
	}
}

KT1_CASE("ORDER-REACH-BY-LAYER", "an attacker closes in by its first weapon that can take the target, not by its longest one") {
	const std::vector<Gun> guns{{240, SURF}, {960, AIR | SURF}, {400, SURF | UNDER, true}, {352, AIR | SURF}};
	KT1_CHECK(Reach(guns, UNDER, true) == 400);   // only the torpedoes reach a dived submarine
	KT1_CHECK(Reach(guns, SURF, false) == 240);   // surfaced: the first gun. PARITY:faf-re CAiAttackerImpl.cpp:1022-1040, UAA0310_unit.bp
	KT1_CHECK(Reach(guns, AIR, false) == 960);
	const std::vector<Gun> aa{{500, AIR}};
	KT1_CHECK(Reach(aa, SURF, false) == 0);       // nothing can take it: the caller keeps the unit's longest, as before
}

KT1_CASE("ORDER-REACH-DIVED", "a dived ship closes in to its torpedo's reach, not to its deck gun's; with no weapon for down there, to the gun's") {
	const auto pick = [](const std::vector<Gun>& guns, bool down) {
		return Orders::AttackWeapon(guns, [](const Gun& g) { return !g.manual; }, [down](const Gun& g) { return SubDive::ShooterLayerHasTargets(down, g.water, false); });
	};
	const std::vector<Gun> ship{{1200, SURF}, {520, SURF | UNDER, true}}, gunOnly{{1200, SURF, false, true}, {900, SURF}};
	KT1_CHECK(pick(ship, false) == 0);
	KT1_CHECK(pick(ship, true) == 1);
	KT1_CHECK(pick(gunOnly, true) == 1);   // the special shot never counts
	KT1_CHECK(pick({}, true) == -1);
}

KT1_CASE("CMB-004-K-REACH", "the longer special shot does not set where an attack order stops") {
	const std::vector<Gun> commander{{15 * MU, SURF}, {22 * MU, SURF, false, true}};   // REQ CMB-004 v6 SF-CMB-4: gun 15; the fixture's special shot 22
	KT1_CHECK(Reach(commander, SURF, false) == 15 * MU);
	KT1_CHECK(Reach({{22 * MU, SURF, false, true}}, SURF, false) == 0);
}

KT1_CASE("N45-REACH-MODE", "T3-LAND-ASSAULT-Z closes to the reach of the gun its mode uses") {
	std::vector<Gun> bot{{60 * MU, SURF}, {70 * MU, SURF}};   // PARITY:XSL0305_unit.bp:231,303
	bot[1].modeOn = false;
	KT1_CHECK(Reach(bot, SURF, false) == 60 * MU);
	bot[0].modeOn = false; bot[1].modeOn = true;
	KT1_CHECK(Reach(bot, SURF, false) == 70 * MU);
}

KT1_CASE("N45-STOP-REACH", "a first dummy weapon shortens the stop; the sniper bot's only until its mode is first changed") {
	KT1_CHECK(Orders::StopReach(60 * MU, 55 * MU, false) == 55 * MU);   // PARITY:XSL0305_unit.bp:204, as built
	KT1_CHECK(Orders::StopReach(70 * MU, 55 * MU, true) == 70 * MU);    // sniper mode
	KT1_CHECK(Orders::StopReach(60 * MU, 55 * MU, true) == 60 * MU);    // and back
	KT1_CHECK(Orders::StopReach(35 * MU, 28 * MU, false) == 28 * MU);   // PARITY:UAL0104_unit.bp:151,182
	KT1_CHECK(Orders::StopReach(35 * MU, 0, false) == 35 * MU);
}

KT1_CASE("N45-AIR-ONLY-GUN", "a gun for aircraft only does not set the reach of an attack on the ground, though it reaches landed aircraft") {
	const auto anti = [](float range) { return Gun{range, AIR | SURF, false, false, false, true, true}; };
	const std::vector<Gun> transY{anti(20 * MU), anti(20 * MU)}, transZ{anti(20 * MU), anti(20 * MU), {22 * MU, SURF}}, bomber{anti(30 * MU), anti(30 * MU), {60 * MU, SURF}};
	KT1_CHECK(Reach(transY, SURF, false) == 0);          // PARITY:UAA0104_unit.bp: its guidance system's 22 is left (AttackReach.h)
	KT1_CHECK(Reach(transZ, SURF, false) == 22 * MU);    // PARITY:XSA0104_unit.bp
	KT1_CHECK(Reach(bomber, SURF, false) == 60 * MU);    // PARITY:DEA0202_unit.bp
	KT1_CHECK(Reach(bomber, AIR, false) == 30 * MU);
	KT1_CHECK(Reach(bomber, SURF, false, AIR) == 30 * MU);   // a landed aircraft
}

KT1_CASE("N45-GUNSHIP", "a gunship circles by its first gun's range, not by its longest") {
	const std::vector<Gun> giant{{30 * MU, SURF | AIR}, {30 * MU, SURF | AIR}, {60 * MU, SURF | AIR}, {60 * MU, SURF | AIR}};   // PARITY:URA0401_unit.bp
	KT1_CHECK(Reach(giant, SURF, false) == 30 * MU);
	KT1_CHECK(Reach(giant, AIR, false) == 30 * MU);
}

KT1_CASE("N45-REACH-UPGRADE", "an Arachnid deputy without its anti-air upgrade closes to its gun's reach") {
	const std::vector<Gun> deputy{{25 * MU, SURF}, {60 * MU, AIR, false, false, true}};   // PARITY:URL0301_unit.bp
	KT1_CHECK(Reach(deputy, SURF, false) == 25 * MU);
	KT1_CHECK(Reach(deputy, AIR, false) == 60 * MU);   // a switched-off weapon still counts: UnitWeapon.cpp:3290
	KT1_CHECK(Orders::LeftOut(true, true, true) && !Orders::LeftOut(true, true, false) && Orders::LeftOut(false, false, false));
}

KT1_CASE("N45-STOP", "a longer gun in reach does not stop the attacker, unless it may not move") {
	KT1_CHECK(Orders::StopsToFire(true, true, true, true));
	KT1_CHECK(!Orders::StopsToFire(false, true, true, true));
	KT1_CHECK(Orders::StopsToFire(false, true, true, false));    // hold position, an idle unit's own attack
	KT1_CHECK(Orders::StopsToFire(false, true, false, true));    // no weapon sets the reach
	KT1_CHECK(!Orders::StopsToFire(false, false, true, false));
}
