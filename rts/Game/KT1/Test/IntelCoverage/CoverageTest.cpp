/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 IntelCoverage core cases (LUA-FREE S07): int_coverage.lua's unit list, periods, countdown and save, by hand from the Lua.

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include "Game/KT1/Core/IntelCoverage/CoverageState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using namespace KT1::Core::IntelCoverage;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

class Units final : public UnitList {
public:
	std::vector<int32_t> list;
	std::vector<std::pair<int32_t, int32_t>> told;
	void All(std::vector<int32_t>& out) override { out = list; }
	bool Exists(int32_t u) override { return std::find(list.begin(), list.end(), u) != list.end(); }
	void SlotIs(int32_t j, int32_t u) override { told.emplace_back(j, u); }
};

Values Production() {
	Values v;
	const auto set = [&v](V k, float x) { v.v[static_cast<size_t>(k)] = x; };
	set(V::Stagger, 1); set(V::CellRule, 1); set(V::ArmyTurns, 1); set(V::RedrawStamp, 1); set(V::RestampOnCell, 1);
	set(V::DetectGridTicks, 4); set(V::FactsGridTicks, 2); set(V::RefTick, 0.1f); set(V::RedrawFraction, 0.25f);
	set(V::ResetCountStart, 2); set(V::ResetCountStep, 1); set(V::ResetGap, 1);
	return v;
}

} // namespace

KT1_CASE("INTCOV-PLAN", "the periods of the production values at 30 steps a second") {
	const Plan p = Plan::From(Production(), 30);
	KT1_CHECK(p.production);
	KT1_CHECK_EQ(p.SG, 12);
	KT1_CHECK_EQ(p.RT, 3);
	KT1_CHECK_EQ(p.FG, 6);
	Values off = Production();
	off.v[static_cast<size_t>(V::CellRule)] = 0;
	KT1_CHECK(!Plan::From(off, 30).production);
}

KT1_CASE("INTCOV-SLOTS", "a dead unit leaves a hole and the next new unit takes it; phase lists follow") {
	SlotBook b;
	Units u;
	b.Reset(64);
	b.SetPhases(4);
	u.list = {5, 9, 13};
	b.List(1, 30, u);
	KT1_CHECK_EQ(b.Count(), 3);
	KT1_CHECK_EQ(b.Phase(1).size(), size_t(3));
	u.list = {5, 13};
	b.Destroyed(9);
	b.List(2, 30, u);
	KT1_CHECK_EQ(b.UnitAt(2), NONE);
	KT1_CHECK_EQ(b.Phase(1)[1], 3);      // the last slot took the freed place
	u.list = {5, 13, 20};
	b.Created();
	b.List(3, 30, u);
	KT1_CHECK_EQ(b.SlotOf(20), 2);
	KT1_CHECK_EQ(b.Phase(0)[0], 2);
	std::vector<int32_t> cand;
	b.Candidates(1, 4, 2, {13}, cand);   // phases 1 and 3, then slot 2 (new)
	KT1_CHECK_EQ(cand.size(), size_t(3));
	KT1_CHECK_EQ(cand.back(), 2);
	Writer w;
	b.Save(w);
	SlotBook c;
	c.Reset(64);
	Reader r(w.Bytes());
	KT1_CHECK(c.Load(r) && r.AtEnd());
	KT1_CHECK_EQ(c.SlotOf(20), 2);
	Writer again;
	c.Save(again);
	KT1_CHECK(again.Bytes() == w.Bytes());
}

KT1_CASE("INTCOV-RESET", "the jammer's countdown: two samples, then off for the gap (INT-008 v2 R2)") {
	State s;
	s.values = Production();
	s.jamming.insert(7);
	s.ArmReset(7, 100, 30);
	KT1_CHECK(!s.ResetStep(7, 129, 30));
	KT1_CHECK_EQ(s.jamReset[7].n, 2);
	KT1_CHECK(!s.ResetStep(7, 130, 30));
	KT1_CHECK(!s.ResetStep(7, 160, 30));
	KT1_CHECK(s.ResetStep(7, 190, 30));
	KT1_CHECK_EQ(s.jamGap[7], 220);
	KT1_CHECK(s.jamReset.empty());
}

KT1_CASE("INTCOV-REACT", "switched back on, a source waits its reactivate time before its fields and fakes (12-057)") {
	State s;
	const int32_t hold = 90;   // PARITY:12-057 3 s ReactivateTime at 30 steps a second
	KT1_CHECK(s.React(7, true, 0, hold));          // never switched off: no hold
	KT1_CHECK(!s.React(7, false, 10, hold));
	KT1_CHECK(!s.React(7, false, 40, hold));
	KT1_CHECK(!s.React(7, true, 50, hold));        // on at 50: dark until 140
	KT1_CHECK(!s.React(7, true, 50, hold));        // a second caller the same step agrees
	KT1_CHECK(!s.React(7, true, 139, hold));
	KT1_CHECK(s.React(7, true, 140, hold));
	KT1_CHECK(s.React(7, true, 141, hold));
	KT1_CHECK(s.reactUntil.empty() && s.reactOff.empty());
	KT1_CHECK(!s.React(8, false, 0, 0));
	KT1_CHECK(s.React(8, true, 1, 0));              // no reactivate time: on at once
	s.React(9, false, 0, hold);
	s.React(9, true, 5, hold);
	s.UnitGone(9);
	KT1_CHECK(s.reactUntil.empty() && s.reactOff.empty());
}

KT1_CASE("INTCOV-STATE", "contact counts over armies, and a save that reads back to the same bytes") {
	State s;
	s.values = Production();
	s.book.Reset(64);
	s.Change(0, 3, Seen::Contact);
	s.Change(1, 3, Seen::Contact);
	s.Change(0, 3, Seen::Sight);
	KT1_CHECK_EQ(s.contacts[3], 1);
	s.Change(1, 3, Seen::None);
	KT1_CHECK(s.contacts.empty());
	s.sources[3].has[CLOAK_FIELD] = true;
	s.sources[3].field[CLOAK_FIELD - FIELD0].has = true;
	s.spoof[3] = {1, 2};
	s.blips[5] = {20, 21};
	s.fakeOf[20] = s.fakeOf[21] = 5;
	s.defs.resize(4);
	s.defs[2].react = 3.0f;
	s.React(3, false, 10, 90);
	s.React(4, false, 10, 90);
	s.React(4, true, 11, 90);
	Writer w;
	Save(s, w);
	State t;
	t.book.Reset(64);
	Reader r(w.Bytes());
	KT1_CHECK(Load(t, 64, r) && r.AtEnd());
	Writer again;
	Save(t, again);
	KT1_CHECK(again.Bytes() == w.Bytes());
	KT1_CHECK(t.blips == s.blips);
	KT1_CHECK(t.reactOff == s.reactOff && t.reactUntil == s.reactUntil && t.defs[2].react == 3.0f);
	t.UnitGone(3);
	KT1_CHECK(t.ArmyOf(0).Of(3) == Seen::Nothing);
}
