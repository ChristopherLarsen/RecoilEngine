/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Exp core cases (LUA-FREE S15): spc_exp.lua's book-keeping, by hand from the Lua.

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
