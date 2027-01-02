/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 tread strip cases: how long one quad grows, and which changed decals go up together.

#include "Game/KT1/Core/TerrainTypes/TreadStrip.h"
#include "Game/KT1/Test/KT1Test.h"

#include <utility>
#include <vector>

using namespace KT1::Core::TerrainTypes;

KT1_CASE("TT-TREADSTRIP-LENGTH", "a quad grows for as long as a mark lives, then the next one starts") {
	KT1_CHECK(StripGoesOn(100.0f, 101.0f, 10.0f));
	KT1_CHECK(StripGoesOn(100.0f, 109.0f, 10.0f));
	KT1_CHECK(!StripGoesOn(100.0f, 110.0f, 10.0f));
}

KT1_CASE("TT-TREADSTRIP-UPLOAD", "close runs go up as one, a far one by itself, none is lost") {
	std::vector<std::pair<std::size_t, std::size_t>> up;
	const auto out = [&](std::size_t first, std::size_t count) { up.emplace_back(first, count); };
	JoinedRun run;
	run.Flush(out);
	KT1_CHECK(up.empty());
	run.Add(0, 1, out);
	run.Add(5, 2, out);
	run.Add(7 + JoinedRun::GAP, 1, out);       // just close enough
	run.Add(100, 3, out);
	run.Flush(out);
	KT1_CHECK(up.size() == 2);
	KT1_CHECK(up[0] == std::make_pair(std::size_t(0), 8 + JoinedRun::GAP));
	KT1_CHECK(up[1] == std::make_pair(std::size_t(100), std::size_t(3)));
}
