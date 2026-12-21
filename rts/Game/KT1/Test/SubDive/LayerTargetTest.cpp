/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/SubDive/LayerTarget.h, engine-free (N1: a surfaced sub is a surface target; a dived one ends a surface attack).

#include "../KT1Test.h"

#include "Game/KT1/Core/SubDive/LayerTarget.h"

#include <vector>

using namespace KT1::Core::SubDive;

namespace {
	constexpr unsigned int SURF = 1u << 2, UNDER = 1u << 3, MOBILE = 1u << 5, AIR = 1u << 7;
}

KT1_CASE("SUBDIVE-LAYER-CAT", "a submarine carries surface on the Water layer and underwater on the Sub layer") {
	KT1_CHECK(SubLayerCategory(UNDER | MOBILE, SURF, UNDER, false) == (SURF | MOBILE));
	KT1_CHECK(SubLayerCategory(SURF | MOBILE, SURF, UNDER, true) == (UNDER | MOBILE));
	KT1_CHECK(SubLayerCategory(MOBILE, SURF, UNDER, true) == (UNDER | MOBILE));
	KT1_CHECK(SubLayerCategory(SURF | UNDER, SURF, UNDER, false) == SURF);
}

KT1_CASE("SUBDIVE-LANDED-AIR-CAT", "DS-000112: a landed aircraft is a surface target and no air target; in flight the reverse") {
	const unsigned int def = AIR | MOBILE;
	const unsigned int down = AirLayerCategory(def, def, AIR, SURF, true);
	const unsigned int up = AirLayerCategory(down, def, AIR, SURF, false);
	KT1_CHECK(down == (SURF | MOBILE));
	KT1_CHECK(up == def);
	KT1_CHECK(LayerAllows(down, SURF, false, false, false));   // a tank's gun
	KT1_CHECK(!LayerAllows(down, AIR, false, false, false));   // an anti-air gun
	KT1_CHECK(!LayerAllows(up, SURF, false, false, false));
	KT1_CHECK(LayerAllows(up, AIR, false, false, false));
	KT1_CHECK(AirLayerCategory(MOBILE, MOBILE, AIR, SURF, true) == MOBILE);   // a decoy, no air target to start with
}

KT1_CASE("SUBDIVE-SEABED-CAP", "a weapon with the seabed cap cannot fire while its owner is on the seabed; others are unaffected") {
	KT1_CHECK(SeabedFireBlocked(true, true));
	KT1_CHECK(!SeabedFireBlocked(true, false));   // on land or in shallows: fires
	KT1_CHECK(!SeabedFireBlocked(false, true));   // the torpedo has no cap
	KT1_CHECK(!SeabedFireBlocked(false, false));
}

KT1_CASE("SUBDIVE-LAYER-ATTACK", "a surface gun attacks a surfaced sub; the attack ends once it dives; a torpedo keeps it") {
	const unsigned int up = SubLayerCategory(UNDER | MOBILE, SURF, UNDER, false);
	const unsigned int down = SubLayerCategory(UNDER | MOBILE, SURF, UNDER, true);
	KT1_CHECK(LayerAllows(up, SURF, false, false, false));     // surfaced: the surface gun may attack
	KT1_CHECK(!LayerAllows(down, SURF, false, false, true));   // dived: no surface weapon can, so the attack ends
	KT1_CHECK(!LayerAllows(up, AIR, false, false, false));     // an anti-air weapon never could
	KT1_CHECK(LayerAllows(down, UNDER, true, false, true));    // a torpedo can attack the dived sub
	KT1_CHECK(!LayerAllows(down, UNDER, false, false, true));  // a weapon that is not a water weapon cannot reach under water
	KT1_CHECK(LayerAllows(down, UNDER, false, true, true));    // unless its owner is itself under water
}

KT1_CASE("SUBDIVE-GROUND-POINT-AIR-ONLY", "DS-000162: a weapon that takes aircraft only has no ground point, and a unit with only such weapons no ground attack") {
	KT1_CHECK(!GroundPointAllowed(AIR, AIR));
	KT1_CHECK(GroundPointAllowed(SURF, AIR) && GroundPointAllowed(UNDER, AIR) && GroundPointAllowed(AIR | SURF, AIR));
	KT1_CHECK(GroundPointAllowed(~0u, AIR) && GroundPointAllowed(0, AIR));
	KT1_CHECK(GroundPointAllowed(AIR, 0));                     // a game with no air category
	const auto uses = [](unsigned int cat) { return cat != UNDER; };   // UNDER stands for a weapon the order does not use
	const auto takes = [](unsigned int cat) { return GroundPointAllowed(cat, AIR); };
	using Weapons = std::vector<unsigned int>;
	KT1_CHECK(!GroundOrderAllowed(Weapons{AIR, AIR}, uses, takes));
	KT1_CHECK(GroundOrderAllowed(Weapons{AIR, SURF}, uses, takes));
	KT1_CHECK(!GroundOrderAllowed(Weapons{AIR, UNDER}, uses, takes));
	KT1_CHECK(GroundOrderAllowed(Weapons{}, uses, takes) && GroundOrderAllowed(Weapons{UNDER}, uses, takes));
}
