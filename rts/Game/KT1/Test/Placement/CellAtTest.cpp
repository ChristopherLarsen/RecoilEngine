/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// A far position falls in the map's edge cell on its own side, whatever the processor does with a float that no int can hold.

#include <algorithm>
#include <cmath>
#include <limits>

#include "Game/KT1/Core/Placement/CellAt.h"
#include "Game/KT1/Test/KT1Test.h"

using KT1::Core::Placement::CellAt;

KT1_CASE("PLC-CELL-FAR", "a point past the range of int falls in the edge cell on its own side") {
	constexpr float INF = std::numeric_limits<float>::infinity();
	for (const float elmos : {3.0e9f, 2.8e11f, 1.0e12f, 1.0e30f, INF}) {   // the cells of 8 and of 128 elmos part from 1.7e10 and 2.7e11
		KT1_CHECK_EQ(CellAt(elmos / 8, 0, 1023), 1023);
		KT1_CHECK_EQ(CellAt(elmos / 128, 0, 63), 63);
		KT1_CHECK_EQ(CellAt(-elmos / 128, 0, 63), 0);
	}
	KT1_CHECK_EQ(CellAt(std::numeric_limits<float>::quiet_NaN(), 0, 63), 0);
}

KT1_CASE("PLC-CELL-SAME", "for every position an int can hold the cell is what limiting after the conversion gave") {
	bool same = true;
	for (int i = -40000; i <= 40000; ++i) {
		const float x = i * 0.37f;
		same = same && CellAt(x / 8, 0, 1023) == std::clamp(int(x) / 8, 0, 1023);
		same = same && CellAt(x / 16, 0, 511) == std::clamp(int(x) / 16, 0, 511);
		same = same && CellAt(x / 128, 0, 63) == std::clamp(int(x / 128), 0, 63);
		same = same && CellAt(x / 8, 1, 1022) == std::clamp(int(std::floor(x / 8)), 1, 1022);
	}
	KT1_CHECK(same);
}
