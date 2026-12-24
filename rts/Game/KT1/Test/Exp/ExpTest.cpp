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

KT1_CASE("SPC-015-N-RECLAIM", "a reclaimed giant leaves its remnant whatever is built (XSL0401_Script.lua:38-44); one killed 40% built leaves none (:140)") {
	State s;
	s.defs.resize(2);
	s.defs[1].spawn = 2;
	s.defs[1].remnant.reclaim = true;
	KT1_CHECK(s.Leaves(1, true, true, 0.0f) && s.Leaves(1, false, true, 0.4f));
	KT1_CHECK(!s.Leaves(1, false, false, 0.4f) && s.Leaves(1, false, false, 1.0f));
	s.defs[1].remnant.reclaim = false;
	KT1_CHECK(!s.Leaves(1, true, true, 0.0f));
	s.defs[1].remnant.delay = 6.4f;                          // a death waits, a reclaim does not
	KT1_CHECK(s.RemnantDelay(1, true) == 0.0f && s.RemnantDelay(1, false) == 6.4f);
}

KT1_CASE("EXP-REMNANT-GLOW", "a remnant's look comes at its period, two remnants out of step, by the step alone") {
	int32_t first = 0, second = 0, both = 0;
	for (int32_t step = 100; step < 136; ++step) {
		const bool a = GlowDue(step, 7, 36), b = GlowDue(step, 8, 36);
		first += a; second += b; both += a && b;
	}
	KT1_CHECK(first == 1 && second == 1 && both == 0);
	KT1_CHECK(GlowDue(5, 7, 1) && GlowDue(6, 7, 1));
	KT1_CHECK(GLOW_BODY_S < GLOW_BEAT_S);
}

KT1_CASE("EXP-BEING-GROUND", "without a target the energy being shoots at a spot up to 20 map units away on each axis (SEnergyBallUnit.lua:75)") {
	KT1_CHECK(GroundSpot(0) == -20.0f && GroundSpot(20) == 0.0f && GroundSpot(2 * BEAM_GROUND_SPREAD) == 20.0f);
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

KT1_RATE_CASE("EXP-EGG-SINK", "an egg sinks its depth at its rate: 1 mu at 0.25 mu/s is 4 s at either step rate, and the record clears exactly then") {
	const int32_t rate = testCase.StepsPerSecond();
	KT1_CHECK(EGG_SINK_DEPTH == 1.0f && EGG_SINK_RATE == 0.25f && EGG_OPEN_RATE == 0.105f && EGG_OVERKILL == 1.16f);
	KT1_CHECK(Steps(1.0f / 0.25f, rate) == 4 * rate);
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

KT1_RATE_CASE("EXP-EGG-OPEN", "a finished egg opens for 6.67 s, evenly to fully open, before its first sink step") {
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

KT1_CASE("EXP-EGG-PETAL", "a petal swings out as in the original's clip: 102 degrees at its widest, then back to rest at 89") {
	constexpr float DEGREES = 57.29578f;
	const float clip[] = {0.0f, 0.1f, 0.2f, 0.6f, 1.1f, 4.0f, 10.8f, 20.6f, 32.6f, 45.7f, 59.3f, 72.4f, 84.1f, 93.5f, 99.8f, 102.1f, 98.7f, 92.3f,
		88.9f, 88.9f, 88.9f};   // PARITY:units/DRLK005/DRLK005_aopen.sca: degrees at each of its 21 keys
	for (int key = 0; key <= 20; ++key) KT1_CHECK(std::abs(EggPetal(static_cast<float>(key) / 20.0f) * DEGREES - clip[key]) < 3.0f);
}

KT1_RATE_CASE("EXP-EGG-CUES", "a hatched egg sounds twice: before its first step of opening and before its first step of sinking") {
	const int32_t rate = testCase.StepsPerSecond();
	State s;
	KT1_CHECK(s.NextEggCue(7, rate) == EggCue::None);
	s.BeginHatch({7, 9, 1, 0});
	const int32_t opening = Steps(EGG_OPEN_KEYS / EGG_OPEN_RATE, rate);
	int32_t opens = 0, sinks = 0, step = 0;
	for (bool gone = false; !gone && step < 20 * rate; ++step) {
		const EggCue cue = s.NextEggCue(7, rate);
		if (cue == EggCue::Open) { ++opens; KT1_CHECK(step == 0); }
		if (cue == EggCue::Sink) { ++sinks; KT1_CHECK(step == opening); }
		if (!s.OpenStep(7, rate)) gone = s.SinkStep(7, rate);
	}
	KT1_CHECK(opens == 1 && sinks == 1 && !s.Hatching(7));
	s.BeginHatch({8, 0, 1, 0});   // an egg of a save older than its opening goes on sinking, without a sound for what it never did
	s.hatching[0].sinkSteps = 3;
	s.LoadedFrom(4);
	KT1_CHECK(s.NextEggCue(8, rate) == EggCue::None);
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

// the 1226 and 1227 releases' record (version 4), field by field: an egg without its opening
namespace {
struct HatchV4 {
	int32_t unit = 0, spawn = 0, def = 0, team = 0, sinkSteps = 0;
	template<class A> void Walk(A& a) { a(unit, spawn, def, team, sinkSteps); }
};
struct StateV4 {
	State s;
	std::vector<HatchV4> hatching;
	template<class A> void Walk(A& a) { a(s.defs, s.due, s.live, hatching, s.retry, s.held, s.building, s.underBy, s.external); }
};
}

KT1_CASE("EXP-SAVE-V4", "a version 4 record loads whole: its sinking egg goes on sinking, and what follows the eggs is in place") {
	StateV4 old;
	old.s.defs.resize(2);
	old.s.defs[1].egg = 1;
	old.hatching = {{7, 9, 1, 3, 2}, {8, 0, 1, 3, 0}};
	old.s.underBy[21] = 22;
	old.s.external[23] = 24;
	Writer w;
	WalkOut a(w);
	a(old);
	Reader r(w.Bytes());
	State t;
	WalkIn in(r, MIN_SAVE_VERSION);
	in(t);
	KT1_CHECK(in.Ok() && r.AtEnd());
	t.LoadedFrom(MIN_SAVE_VERSION);
	KT1_CHECK(t.hatching.size() == 2 && t.hatching[0].unit == 7 && t.hatching[0].spawn == 9 && t.hatching[0].sinkSteps == 2 && t.hatching[1].unit == 8);
	KT1_CHECK(t.underBy.at(21) == 22 && t.external.at(23) == 24 && t.letsOut.empty());
	t.LetsOut(24, 100, LET_OUT_BAY, 30);
	KT1_CHECK(!t.Home(24));   // a maker from before the homes has none
	t.homes[24] = {10.0f, 20.0f};
	KT1_CHECK(!t.OpenStep(7, 30));
	const int32_t before = t.hatching[0].sinkSteps;
	KT1_CHECK(!t.SinkStep(7, 30) && t.hatching[0].sinkSteps == before + 1);
	Writer now;   // written again as the newest version, which opens nothing either
	WalkOut b(now);
	b(t);
	Reader again(now.Bytes());
	State u;
	WalkIn newest(again, SAVE_VERSION);
	newest(u);
	u.LoadedFrom(SAVE_VERSION);
	KT1_CHECK(newest.Ok() && again.AtEnd() && u.hatching.size() == 2 && !u.OpenStep(7, 30) && u.LettingOut(24, 159));
	KT1_CHECK(u.Home(24) && u.Home(24)->x == 10.0f && u.Home(24)->z == 20.0f);
	Reader wrong(w.Bytes());   // the same bytes are no newest record
	State v;
	WalkIn misread(wrong, SAVE_VERSION);
	misread(v);
	KT1_CHECK(!misread.Ok() || !wrong.AtEnd());
}
