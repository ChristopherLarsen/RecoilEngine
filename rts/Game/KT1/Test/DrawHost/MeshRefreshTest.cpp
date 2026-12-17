/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/DrawHost/MeshRefresh.h"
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
