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

KT1_CASE("SUBDIVE-SURFACED-TORPEDO", "a torpedo (surfacenh, underwater) attacks a submarine on either layer; a surface gun only the surfaced one") {
	constexpr unsigned int NOHOVER = 1u << 4;
	const unsigned int up = SubLayerCategory(UNDER | MOBILE, SURF | NOHOVER, UNDER, false);
	const unsigned int down = SubLayerCategory(up, SURF | NOHOVER, UNDER, true);
	KT1_CHECK(up == (SURF | NOHOVER | MOBILE));
	KT1_CHECK(down == (UNDER | MOBILE));
	KT1_CHECK(LayerAllows(up, NOHOVER | UNDER, true, false, false));
	KT1_CHECK(LayerAllows(down, NOHOVER | UNDER, true, false, true));
	KT1_CHECK(LayerAllows(up, SURF, false, false, false));
	KT1_CHECK(!LayerAllows(down, SURF, false, false, true));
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

KT1_CASE("SUBDIVE-LAND-TORPEDO", "a torpedo launcher holds its fire while its unit is on land; guns and a unit in the water are unaffected") {
	KT1_CHECK(LandTorpedoBlocked(true, true));
	KT1_CHECK(!LandTorpedoBlocked(true, false));
	KT1_CHECK(!LandTorpedoBlocked(false, true));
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
	KT1_CHECK(!GroundPointAllowed(AIR, AIR, false));
	KT1_CHECK(GroundPointAllowed(SURF, AIR, false) && GroundPointAllowed(UNDER, AIR, false) && GroundPointAllowed(AIR | SURF, AIR, false));
	KT1_CHECK(GroundPointAllowed(~0u, AIR, false) && GroundPointAllowed(0, AIR, false));
	KT1_CHECK(GroundPointAllowed(AIR, 0, false));                     // a game with no air category
	const auto uses = [](unsigned int cat) { return cat != UNDER; };   // UNDER stands for a weapon the order does not use
	const auto takes = [](unsigned int cat) { return GroundPointAllowed(cat, AIR, false); };
	using Weapons = std::vector<unsigned int>;
	KT1_CHECK(!GroundOrderAllowed(Weapons{AIR, AIR}, uses, takes));
	KT1_CHECK(GroundOrderAllowed(Weapons{AIR, SURF}, uses, takes));
	KT1_CHECK(!GroundOrderAllowed(Weapons{AIR, UNDER}, uses, takes));
	KT1_CHECK(GroundOrderAllowed(Weapons{}, uses, takes) && GroundOrderAllowed(Weapons{UNDER}, uses, takes));
}

KT1_CASE("SUBDIVE-NO-GROUND-WEAPON", "DS-000198: a no-ground anti-air gun that reaches landed aircraft takes no ground point and no ground unit") {
	struct Gun { unsigned int only; bool noGround; };
	const Gun antiAir = {AIR | SURF, true}, surface = {SURF, false};
	const auto point = [](const Gun& g) { return GroundPointAllowed(g.only, AIR, g.noGround); };
	KT1_CHECK(!point(antiAir) && point(surface));
	KT1_CHECK(point({AIR | SURF, false}));                     // the same categories without the flag
	// a transport with both still takes the order, for its surface guns; with the anti-air guns alone it does not
	const auto all = [](const Gun&) { return true; };
	KT1_CHECK(GroundOrderAllowed(std::vector<Gun>{surface, antiAir}, all, point));
	KT1_CHECK(!GroundOrderAllowed(std::vector<Gun>{antiAir, antiAir}, all, point));
	// units: its def's categories say what is an aircraft, landed or not
	KT1_CHECK(AircraftOnlyAllows(AIR | MOBILE, antiAir.only, AIR, true));
	KT1_CHECK(!AircraftOnlyAllows(SURF | MOBILE, antiAir.only, AIR, true));
	KT1_CHECK(AircraftOnlyAllows(SURF | MOBILE, antiAir.only, AIR, false));
	KT1_CHECK(AircraftOnlyAllows(SURF | MOBILE, SURF | UNDER, AIR, true));   // a torpedo keeps its ships
}

KT1_CASE("SUBDIVE-AIR-WHEN-DOWN", "DAA0206: the guided-missile aircraft takes an aircraft in flight only while it is down") {
	constexpr unsigned int AIR = 1, SURF = 2, MOBILE = 4;
	const unsigned int flying = MOBILE | AIR, down = MOBILE | SURF;
	KT1_CHECK(ShooterLayerTakesAir(true, down, flying, AIR));     // landed or afloat: the aircraft
	KT1_CHECK(!ShooterLayerTakesAir(true, flying, flying, AIR));  // in flight: not
	KT1_CHECK(ShooterLayerTakesAir(true, flying, down, AIR));     // in flight: the ground, a landed aircraft too
	KT1_CHECK(ShooterLayerTakesAir(false, flying, flying, AIR));  // every other unit
}

KT1_CASE("SUBDIVE-SHOOTER-LAYER", "a dived ship's deck guns and anti-air racks have no target; its torpedoes and missiles keep theirs") {
	KT1_CHECK(!ShooterLayerHasTargets(true, false, false));   // a deck gun, an anti-air rack
	KT1_CHECK(ShooterLayerHasTargets(true, true, false));     // a torpedo, an anti-torpedo
	KT1_CHECK(ShooterLayerHasTargets(true, false, true));     // the missiles of a missile submarine
	KT1_CHECK(ShooterLayerHasTargets(false, false, false) && ShooterLayerHasTargets(false, true, false));   // at the surface: all
}
