/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
#include "../KT1Test.h"

#include "Game/KT1/Core/ShotFollower/ShotMesh.h"

using namespace KT1::Core::ShotFollower;

KT1_CASE("SHOT-MESH-CUTOFF", "a projectile mesh draws at its scale inside its cut-off and not past it; it replaces the slug") {
	const MeshLook m{0.2f, 1040.0f};   // a cut-off of 130 map units
	KT1_CHECK(MeshScaleAt(m, 500.0f) == 0.2f);
	KT1_CHECK(MeshScaleAt(m, 1040.0f) == 0.2f);
	KT1_CHECK(MeshScaleAt(m, 1041.0f) == 0.0f);
	KT1_CHECK(MeshScaleAt({0.5f, -1.0f}, 1e6f) == 0.5f);     // no cut-off
	KT1_CHECK(MeshScaleAt({0.0f, -1.0f}, 10.0f) == 0.0f);    // no scale: nothing
	KT1_CHECK(SlugDraws(false));
	KT1_CHECK(!SlugDraws(true));
}

KT1_CASE("SHOT-MESH-MISSING", "a missing projectile mesh is reported once a file, not once a weapon") {
	std::set<std::string> reported;
	KT1_CHECK(FirstReport(reported, "a.s3o"));
	KT1_CHECK(!FirstReport(reported, "a.s3o"));
	KT1_CHECK(FirstReport(reported, "b.s3o"));
}
