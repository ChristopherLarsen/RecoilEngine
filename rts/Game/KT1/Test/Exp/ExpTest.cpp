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

KT1_CASE("EXP-DS145-REMNANT-AFTER-LOAD", "a loaded game knows every live remnant to make unselectable again") {
	State s;
	for (int32_t u = 1; u <= 3; ++u) { Live r; r.unit = u; s.live.push_back(r); }
	s.Drop(1);
	Writer w;
	WalkOut a(w);
	a(s);
	Reader rd(w.Bytes());
	State t;
	WalkIn in(rd);
	in(t);
	KT1_CHECK(in.Ok() && rd.AtEnd());
	KT1_CHECK(t.RemnantUnits() == std::vector<int32_t>({1, 3}));
	KT1_CHECK(State{}.RemnantUnits().empty());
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
	s.BeginHatch({7, 9, 1, 0});
	KT1_CHECK(s.Hatching(7) && !s.Hatching(8));
	KT1_CHECK(s.HatchOverkill(7) == std::optional<float>(1.16f));
	KT1_CHECK(!s.HatchOverkill(8).has_value());
	s.BeginHatch({8, 0, 1, 0});   // spawn not made: the egg still hatches (sinks), but no forced overkill
	KT1_CHECK(s.Hatching(8) && !s.HatchOverkill(8).has_value());
	s.EndHatch(7);
	s.EndHatch(7);   // harmless: nothing left to end
	KT1_CHECK(!s.Hatching(7) && !s.HatchOverkill(7).has_value());
	s.EndHatch(8);
	KT1_CHECK(!s.Hatching(8) && !s.HatchOverkill(8).has_value() && s.hatching.empty());
}

KT1_CASE("EXP-EGG-ONCE", "a repeated finish cannot spawn twice or reset the original sink clock") {
	State s;
	KT1_CHECK(s.BeginHatch(7, 0, 1, 0));
	KT1_CHECK(!s.BeginHatch(7, 0, 1, 0));
	s.HatchSpawned(7, 9);
	KT1_CHECK(!s.SinkStep(7, 30));
	KT1_CHECK(!s.BeginHatch(7, 8, 1, 0));
	KT1_CHECK(s.hatching.size() == 1 && s.hatching[0].sinkSteps == 1 && s.hatching[0].spawn == 9);
	s.EndHatch(9);
	KT1_CHECK(s.Hatching(7) && !s.HatchOverkill(7));
	s.EndHatch(7);
	s.HatchSpawned(7, 10);
	KT1_CHECK(s.hatching.empty());
}

KT1_RATE_CASE("EXP-EGG-SINK", "an egg sinks its depth at its rate: 21 mu at 5.25 mu/s is 4 s at either step rate, and the record clears exactly then") {
	const int32_t rate = testCase.StepsPerSecond();
	KT1_CHECK(EGG_SINK_DEPTH == 21.0f && EGG_SINK_RATE == 5.25f && EGG_OPEN_RATE == 0.105f && EGG_OVERKILL == 1.16f);
	KT1_CHECK(Steps(21.0f / 5.25f, rate) == 4 * rate);
	KT1_CHECK(Steps(EGG_SINK_DEPTH / EGG_SINK_RATE, rate) == 4 * rate);
	State s;
	s.BeginHatch({7, 9, 1, 0});
	KT1_CHECK(!s.SinkStep(8, rate) && s.Hatching(7) && s.hatching[0].sinkSteps == 0);   // stepping another unit changes nothing
	const int32_t total = Steps(EGG_SINK_DEPTH / EGG_SINK_RATE, rate);
	for (int32_t step = 1; step < total; ++step)
		KT1_CHECK(!s.SinkStep(7, rate) && s.Hatching(7) && s.hatching[0].sinkSteps == step);
	KT1_CHECK(total == 4 * rate && s.hatching.size() == 1 && s.hatching[0].sinkSteps == total - 1);
	KT1_CHECK(s.SinkStep(7, rate) && !s.Hatching(7) && s.hatching.empty());   // exactly at the 4 s step
	KT1_CHECK(!s.SinkStep(7, rate) && s.hatching.empty());   // already gone: harmless
}

KT1_RATE_CASE("EXP-EGG-OPEN", "a finished egg opens for 6.67 s, eased to fully open, before its first sink step") {
	const int32_t rate = testCase.StepsPerSecond();
	State s;
	s.BeginHatch({7, 9, 1, 0});
	KT1_CHECK(!s.OpenStep(8, rate).has_value());
	const int32_t total = Steps(EGG_OPEN_KEYS / EGG_OPEN_RATE, rate);
	KT1_CHECK(total >= 6 * rate && total <= 7 * rate);
	float last = 0.0f;
	for (int32_t step = 1; step <= total; ++step) {
		const std::optional<float> open = s.OpenStep(7, rate);
		KT1_CHECK(open.has_value() && *open > last && *open <= 1.0f);
		last = open.value_or(0.0f);
	}
	KT1_CHECK(last == 1.0f && !s.OpenStep(7, rate).has_value());
	KT1_CHECK(s.Hatching(7) && s.hatching[0].sinkSteps == 0 && s.SunkShare(7, rate) == 0.0f);
	KT1_CHECK(!s.SinkStep(7, rate) && s.SunkShare(7, rate) > 0.0f);
}

KT1_CASE("EXP-EGG-SAVE", "a hatch in flight reads back to the same bytes; a cut save is refused") {
	State s;
	s.defs.resize(2);
	s.defs[1].egg = 2;
	s.BeginHatch(7, 9, 1, 3);
	KT1_CHECK(!s.SinkStep(7, 30) && !s.SinkStep(7, 30) && s.hatching[0].sinkSteps == 2);
	Writer w;
	WalkOut a(w);
	a(s);
	Reader rd(w.Bytes());
	State t;
	WalkIn in(rd);
	in(t);
	KT1_CHECK(in.Ok() && rd.AtEnd());
	KT1_CHECK(t.Hatching(7) && t.hatching.size() == 1 && t.hatching[0].spawn == 9 && t.hatching[0].def == 1 && t.hatching[0].team == 3 && t.hatching[0].sinkSteps == 2);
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
