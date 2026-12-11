/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Exp core cases (LUA-FREE S15): spc_exp.lua's book-keeping, by hand from the Lua.

#include <cmath>
#include <string>

#include "Game/KT1/Core/Exp/ExpState.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Exp;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::WalkIn;
using KT1::Core::Registry::WalkOut;
using KT1::Core::Registry::Writer;
}

KT1_CASE("EXP-REMNANT", "SPC-015 v10 R7: a script removal leaves nothing; a reclaim only where the data says so") {
	State s;
	s.defs.resize(3);
	s.defs[1].spawn = 2;
	KT1_CHECK(s.Leaves(1, false, false) && !s.Leaves(1, true, false) && !s.Leaves(1, false, true) && !s.Leaves(2, false, false));
	s.defs[1].remnant.reclaim = true;
	KT1_CHECK(s.Leaves(1, true, true) && s.Leaves(1, false, true) && !s.Leaves(1, true, false));
}

KT1_CASE("EXP-LIST", "a removed remnant's place is taken by the last; a build's slot count never goes below 0") {
	State s;
	for (int32_t u = 1; u <= 3; ++u) { Live r; r.unit = u; s.live.push_back(r); }
	s.Drop(0);
	KT1_CHECK(s.live.size() == 2 && s.live[0].unit == 3 && !s.IsRemnant(1) && s.IsRemnant(2));
	s.BuildEnded(7);
	KT1_CHECK(s.building[7] == 0);
	KT1_CHECK(Steps(0.25f, 30) == 8 && Steps(2, 30) == 60);
}

KT1_CASE("EXP-SAVE", "a save that reads back to the same bytes; a cut one is refused") {
	State s;
	s.defs.resize(2);
	s.defs[1].remnant.lifetime = 4.0f;
	s.due.push_back({1, 2, 3, 4, 5, 6});
	s.retry[4] = {-7, 0, {1, 2, 3}};
	s.underBy[8] = 9;
	Live r;
	r.until = 5;
	s.live.push_back(r);
	Writer w;
	WalkOut a(w);
	a(s);
	Reader rd(w.Bytes());
	State t;
	WalkIn in(rd);
	in(t);
	KT1_CHECK(in.Ok() && rd.AtEnd());
	Writer again;
	WalkOut b(again);
	b(t);
	KT1_CHECK(again.Bytes() == w.Bytes());
	const std::string half = w.Bytes().substr(0, w.Bytes().size() / 2);
	Reader cut(half);
	State u;
	WalkIn broken(cut);
	broken(u);
	KT1_CHECK(!broken.Ok());
}

KT1_CASE("EXP-EGG", "a finished egg hatches where it stands; a hatching egg killed with a spawn standing is forced overkill") {
	State s;
	s.defs.resize(3);
	s.defs[1].egg = 2;
	s.BeginHatch({7, 9, 1, 0, 12.0f});
	KT1_CHECK(s.Hatching(7) && !s.Hatching(8));
	KT1_CHECK(s.HatchOverkill(7) == std::optional<float>(1.16f));
	KT1_CHECK(!s.HatchOverkill(8).has_value());
	s.EndHatch(7);
	s.EndHatch(7);   // harmless: nothing left to end
	KT1_CHECK(!s.Hatching(7) && !s.HatchOverkill(7).has_value() && s.hatching.empty());
}

KT1_RATE_CASE("EXP-EGG-SINK", "an egg sinks about one elmo at a quarter elmo a second: 1.05 elmos at 0.2625 elmos/s is 4 s at either step rate") {
	const int32_t rate = testCase.StepsPerSecond();
	KT1_CHECK(EGG_SINK_DEPTH == 1.05f && EGG_SINK_RATE == 0.2625f && EGG_OPEN_RATE == 0.105f && EGG_OVERKILL == 1.16f);
	KT1_CHECK(Steps(1.05f / 0.2625f, rate) == 4 * rate);
	const float startY = 100.0f;
	const float drop = startY - NextHatchY(startY, startY, rate);   // one step: the rate's share of a second, in elmos (no MU factor)
	KT1_CHECK(std::abs(drop - 0.2625f / static_cast<float>(rate)) < 0.0001f);
	KT1_CHECK(NextHatchY(startY, startY - 1.05f + 0.001f, rate) == startY - 1.05f);   // floored at the depth
	float y = startY;
	int32_t steps = 0;
	while (y > startY - 1.05f && steps < 8 * rate) { y = NextHatchY(startY, y, rate); ++steps; }
	KT1_CHECK(y == startY - 1.05f);
	KT1_CHECK(steps >= 4 * rate - 1 && steps <= 4 * rate + 1);   // accumulated float steps may land a step either side
}

KT1_CASE("EXP-EGG-SAVE", "a hatch in flight reads back to the same bytes; a cut save is refused") {
	State s;
	s.defs.resize(2);
	s.defs[1].egg = 2;
	s.BeginHatch(7, 9, 1, 3, 12.5f);
	Writer w;
	WalkOut a(w);
	a(s);
	Reader rd(w.Bytes());
	State t;
	WalkIn in(rd);
	in(t);
	KT1_CHECK(in.Ok() && rd.AtEnd());
	KT1_CHECK(t.Hatching(7) && t.hatching.size() == 1 && t.hatching[0].spawn == 9 && t.hatching[0].def == 1 && t.hatching[0].team == 3 && t.hatching[0].startY == 12.5f);
	Writer again;
	WalkOut b(again);
	b(t);
	KT1_CHECK(again.Bytes() == w.Bytes());
	const std::string half = w.Bytes().substr(0, w.Bytes().size() / 2);
	Reader cut(half);
	State u;
	WalkIn broken(cut);
	broken(u);
	KT1_CHECK(!broken.Ok());
}
