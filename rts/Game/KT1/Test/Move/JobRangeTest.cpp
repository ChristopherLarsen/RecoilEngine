/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/Move/JobRange.h"
#include <vector>

KT1_CASE("PATHPROBE-JOBS","movement groups preserve every job id and phase coverage in reverse scheduling order") {
	using namespace KT1::Core::Move;
	for (int n : {0,1,7,8,9,15,16,17,99,2398,4000,4097,65535}) {
		for (int width : {1,2,3,4,8,16,32,64}) {
			std::vector<int> visits(n);
			for (int j=JobCount(n,width)-1;j>=0;--j) {
				int expected=j*width;
				RunGroup(n,width,j,[&](int i) {
					KT1_CHECK(i==expected++);
					KT1_CHECK(i>=0 && i<n);
					++visits.at(i);
				});
			}
			for (int count:visits) KT1_CHECK(count==1);
		}
	}
}
