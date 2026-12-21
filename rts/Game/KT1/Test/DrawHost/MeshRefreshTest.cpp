/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/DrawHost/MeshRefresh.h"
#include "Game/KT1/Core/DrawHost/MinimapModel.h"
#include "Game/KT1/Core/DrawHost/ViewerSight.h"
#include <array>
#include <limits>

KT1_CASE("ASYNCVIEW-GEOMETRY", "mesh frames require both passes, an advancing bounded pose and complete instance ranges") {
	using namespace KT1::Core::DrawHost;
	struct Draw { unsigned indexCount, instanceCount, baseInstance; };
	std::array<Draw,2> commands{{{6,2,0},{12,4000,2}}};
	KT1_CHECK(ValidInstances(commands,4002));
	KT1_CHECK(!ValidInstances(commands,4001));
	KT1_CHECK(!ValidInstances(commands,4003));
	commands[1].baseInstance = 1;
	KT1_CHECK(!ValidInstances(commands,4002));
	commands[1] = {0,4000,2};
	KT1_CHECK(!ValidInstances(commands,4002));
	for (int mask=0; mask<16; ++mask) {
		KT1_CHECK(MeshRefresh(mask&1,mask&2,mask&4,mask&8,0.1f,0.8f) == (mask==15));
	}
	for (float t: {-1.f,0.f,0.4f,0.5f,1.1f,std::numeric_limits<float>::quiet_NaN()})
		KT1_CHECK(!MeshRefresh(true,4000,true,true,0.5f,t));
}

KT1_CASE("ASYNCVIEW-CAMERA", "camera translations preserve inverse projection and reject large or invalid shifts") {
	using namespace KT1::Core::DrawHost;
	KT1_CHECK(!SafePan({0,0,0}));
	KT1_CHECK(!SafePan({17,0,0}));
	KT1_CHECK(!SafePan({std::numeric_limits<float>::quiet_NaN(),1,0}));
	KT1_CHECK(SafePan({0,16,0}));
	// Non-affine invertible projection with w=-z and z'=1.
	const ViewMatrix p{2,0,0,0, 0,4,0,0, 0,0,0,-1, 0,0,1,0};
	const ViewMatrix inv{0.5f,0,0,0, 0,0.25f,0,0, 0,0,0,1, 0,0,-1,0};
	for (int k=-256;k<=256;++k) {
		PanStep d{k/32.f, k/64.f, k/128.f};
		auto a=ShiftView(p,d), b=ShiftInverse(inv,d);
		KT1_CHECK(a[12]==-2*d[0] && a[13]==-4*d[1] && a[15]==d[2]);
		for (int i=0;i<4;++i) for (int j=0;j<4;++j) {
			float cell=0;
			for (int q=0;q<4;++q) cell+=a[q*4+i]*b[j*4+q];
			KT1_CHECK(cell==float(i==j));
		}
	}
}

KT1_CASE("MINIMAP-MODEL-HIDDEN", "DS-000087: a hidden unit or prop, or a unit kept off the minimap, has no model there") {
	using namespace KT1::Core::DrawHost;
	KT1_CHECK(OnMinimap({false, false, true}));
	KT1_CHECK(!OnMinimap({true, false, true}));    // stored in a carrier, or a prop under a building
	KT1_CHECK(!OnMinimap({false, true, true}));    // Spring.SetUnitNoMinimap
	KT1_CHECK(!OnMinimap({false, false, false}));  // an enemy out of sight
}

KT1_CASE("VIEWER-REMEMBERED", "INT-006 v4 R1, DS-000116: a structure seen before stays known with no sight and no radar; a mobile unit does not") {
	using namespace KT1::Core::DrawHost;
	KT1_CHECK(Exists(SIGHT_BEFORE, true) && TypeKnown(SIGHT_BEFORE, true) && KnownBefore(SIGHT_BEFORE, true));
	KT1_CHECK(!Exists(SIGHT_BEFORE, false) && !TypeKnown(SIGHT_BEFORE, false) && !KnownBefore(SIGHT_BEFORE, false));
	KT1_CHECK(!Exists(0, true) && !TypeKnown(0, true));
	const int contact = SIGHT_RADAR | SIGHT_TRACKED;   // never seen
	for (const bool immobile: {false, true}) {
		KT1_CHECK(Exists(contact, immobile) && !TypeKnown(contact, immobile) && !KnownBefore(contact, immobile));
		KT1_CHECK(Exists(contact | SIGHT_BEFORE, immobile) && TypeKnown(contact | SIGHT_BEFORE, immobile));
		KT1_CHECK(Exists(SIGHT_NOW, immobile) && TypeKnown(SIGHT_NOW, immobile));
	}
}
