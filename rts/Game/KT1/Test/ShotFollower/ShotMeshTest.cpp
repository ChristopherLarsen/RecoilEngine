/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
#include "../KT1Test.h"

#include <cmath>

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

KT1_CASE("SHOT-MESH-LEAST", "a small shot keeps its least length on screen, up to its growth limit, and is never made smaller") {
	const float pixel = ReferencePixel(0.5f);     // 1 elmo from the eye a 1080-line view is 1 elmo high
	KT1_CHECK(pixel * REFERENCE_VIEW_HEIGHT == 1.0f);
	const MeshLook shell{0.5f, 2000.0f, 2.0f, 6.0f, 4.0f};     // 1 elmo long
	KT1_CHECK(MeshScaleAt(shell, 90.0f, pixel) == 0.5f);       // 12 pixels long: as it is
	KT1_CHECK(std::fabs(MeshScaleAt(shell, 360.0f, pixel) - 1.0f) < 1e-4f);     // 3 pixels long: doubled
	KT1_CHECK(MeshScaleAt(shell, 1800.0f, pixel) == 2.0f);     // never more than the limit
	KT1_CHECK(MeshScaleAt(shell, 2001.0f, pixel) == 0.0f);     // the cut-off stays
	KT1_CHECK(MeshScaleAt({0.5f, 2000.0f, 2.0f}, 1800.0f, pixel) == 0.5f);     // no least length given
	KT1_CHECK(MeshScaleAt({0.5f, 2000.0f, 2.0f, 6.0f}, 1800.0f, pixel) == 0.5f);     // no growth allowed
	KT1_CHECK(MeshScaleAt({0.5f, 2000.0f, 0.0f, 6.0f, 4.0f}, 1800.0f, pixel) == 0.5f);     // an unknown length
}

KT1_CASE("SHOT-MESH-MISSING", "a missing projectile mesh is reported once a file, not once a weapon") {
	std::set<std::string> reported;
	KT1_CHECK(FirstReport(reported, "a.s3o"));
	KT1_CHECK(!FirstReport(reported, "a.s3o"));
	KT1_CHECK(FirstReport(reported, "b.s3o"));
}
