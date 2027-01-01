/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Placement: a mobile def flagged need_mobile_build="1" is placed by a non-factory builder (a structure kind),
// and queued by a factory; unflagged, shipped behaviour is unchanged.

#include "Game/KT1/Core/HudBuildKeys/Groups.h"
#include "Game/KT1/Core/HudKit/UnitText.h"
#include "Game/KT1/Core/Placement/PlacementKinds.h"
#include "Game/KT1/Test/KT1Test.h"
#include "Game/KT1/Test/TestIdent.h"

KT1_CASE("MB-KIND", "flagged mobile and flying defs are structure kinds, with the structure layers and variation") {
	KT1::Core::Placement::PlacementConfig c;	// default_ground_variation 1 map unit (PARITY:FLATTEN-4)
	KT1::Core::Placement::DefFacts d;
	d.canMove = true;
	d.floatOnWater = true;
	d.mobileBuild = true;
	const auto k = KT1::Core::Placement::MakeKind(d, c);
	KT1_CHECK(k.structure);
	KT1_CHECK(k.layers.water);
	KT1_CHECK_EQ(k.variation, 8.0f);
	d.mobileBuild = false;
	KT1_CHECK(!KT1::Core::Placement::MakeKind(d, c).structure);
	d.canMove = false;
	d.canFly = true;
	d.mobileBuild = true;
	KT1_CHECK(KT1::Core::Placement::MakeKind(d, c).structure);
}

KT1_CASE("MB-OCCUPANCY", "engineer-placed mobile frames stop claiming a structure site after completion") {
	using KT1::Core::Placement::StructureOnSite;
	KT1_CHECK(StructureOnSite(true, true, true));
	KT1_CHECK(!StructureOnSite(true, true, false));
	KT1_CHECK(StructureOnSite(true, false, false));
	KT1_CHECK(!StructureOnSite(false, false, true));
}

KT1_CASE("PLACE-FAKE-CONTACT", "DS-000182: a jammer's false contact does not move but is no structure, so it holds no building site") {
	namespace P = KT1::Core::Placement;
	P::PlacementConfig c;
	P::DefFacts d;                       // an immobile def, as spc_blip is
	const P::Kind building = P::MakeKind(d, c);
	KT1_CHECK(building.structure);
	KT1_CHECK(P::StructureOnSite(building.structure, d.mobileBuild, false));
	d.fake = true;
	const P::Kind fake = P::MakeKind(d, c);
	KT1_CHECK(!fake.structure);
	KT1_CHECK(!P::StructureOnSite(fake.structure, d.mobileBuild, false));
	KT1_CHECK(!P::StructureOnSite(fake.structure, d.mobileBuild, true));
}

KT1_CASE("MB-PLACED", "need_mobile_build=1 is Placed and not Structure; 0 or absent is neither") {
	KT1::Core::HudKit::Def d;
	d.canMove = true;
	d.speed = 10.0f;
	d.params["need_mobile_build"] = "1";
	KT1_CHECK(d.Placed());
	KT1_CHECK(!d.Structure());
	d.params["need_mobile_build"] = "0";
	KT1_CHECK(!d.Placed());
	d.params.erase("need_mobile_build");
	KT1_CHECK(!d.Placed());
	KT1_CHECK(!d.Structure());
}

KT1_CASE("MB-GROUP", "a placed kind reaches a builder group as a structure, never the factory path") {
	KT1::Core::HudBuildKeys::Table t;
	t.groups = {{"mega", "Mega", {"ARTY"}, {}}};
	const KT1::Core::HudBuildKeys::Kind k{"mega_test", "Mega", KT1::Test::Is("T4-BLD-ARTY"), true};
	const auto& g = t.groups[0];
	const auto placed = t.Place(g, true, 42, k);
	KT1_CHECK(placed && placed->id == 42 && placed->tier == 4 && placed->rank == 1);
	KT1_CHECK(!t.Place(g, false, 42, k));
}
