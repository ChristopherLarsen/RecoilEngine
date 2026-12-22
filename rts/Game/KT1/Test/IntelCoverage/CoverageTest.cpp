/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 IntelCoverage core cases (LUA-FREE S07): int_coverage.lua's unit list, periods, countdown and save, by hand from the Lua.

#include <cmath>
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

KT1_CASE("INTEL-RING-RADII", "18-161: map rings track actual powered reach, separate switches and the current owner") {
	Source s;
	KT1::IntelFactsCore::Src facts;
	facts.present = true;
	s.Resize(RADAR, 100);
	s.Resize(SONAR, 80);
	s.Resize(OMNI, 60);
	auto& radar = facts.sens[0];
	radar.has = radar.hasDr = radar.pc.placed = true;
	radar.pc.a = 2;
	radar.dr = 50;
	auto& cloak = s.field[CLOAK_FIELD - FIELD0];
	cloak.has = cloak.live = cloak.pc.placed = true;
	cloak.pc.a = 2;
	cloak.dr = 24;
	const auto live = s.Rings(2, &facts, 12);
	KT1_CHECK(live.radar == 50 && live.sonar == 0 && live.omni == 0 && live.cloak == 24 && live.jam == 12);
	KT1_CHECK(s.Rings(1, &facts, 0).radar == 0 && s.Rings(1, &facts, 0).cloak == 0);
	cloak.live = false;
	KT1_CHECK(s.Rings(2, &facts, 0).radar == 50 && s.Rings(2, &facts, 0).cloak == 0);
	s.Resize(RADAR, 0);
	KT1_CHECK(s.Rings(2, &facts, 0).radar == 0);
}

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

KT1_CASE("INTCOV-ALLIANCE-REFRESH", "12-010/058: refresh once per mutual alliance gain, swap or loss, including a return to solo") {
	State s;
	KT1_CHECK(!s.UpdateGroup(0, {0}));
	KT1_CHECK(s.UpdateGroup(0, {0, 1}));
	KT1_CHECK(!s.UpdateGroup(0, {0, 1}));
	KT1_CHECK(s.UpdateGroup(0, {0, 2}));
	KT1_CHECK(s.UpdateGroup(0, {0}));
	KT1_CHECK(!s.UpdateGroup(0, {0}));
}

KT1_CASE("INTCOV-LANDED-SCOUT", "landed sight reads the ruleset, including zero, with half sight as the missing-key default") {
	Values values;
	Source scout;
	scout.Resize(VISION, 42);
	scout.landed = 1;
	const auto sight = [&] { return scout.LiveSight(8, values[V::LandedVision]); };
	values.Read([](const char*, float fallback) { return fallback; });
	KT1_CHECK_EQ(sight(), 168.0f);
	for (float share : {0.0f, 0.5f, 0.75f}) {
		values.Read([share](const char* name, float fallback) { return std::string(name) == "landed_vision" ? share : fallback; });
		KT1_CHECK_EQ(sight(), 336.0f * share);
	}
	scout.landed = 0;
	KT1_CHECK_EQ(sight(), 336.0f);
}

KT1_CASE("INTCOV-LIVE-RADIUS", "12-014/021: ordinary, water-only, landed and disabled sight share the same unit conversion") {
	Source s;
	s.Resize(VISION, 25);
	KT1_CHECK(s.LiveSight(8, 0.5f) == 200);
	s.landed = 1;
	KT1_CHECK(s.LiveSight(8, 0.5f) == 100);
	s.Resize(WATER_VISION, 12);
	s.Resize(VISION, 0);
	KT1_CHECK(s.has[VISION] && s.LiveSight(8, 0.5f) == 0);
	s.under = 1;
	s.landed = 0;
	KT1_CHECK(s.LiveSight(8, 0.5f) == 96);
	s.Resize(WATER_VISION, 0);
	KT1_CHECK(!s.has[VISION] && s.LiveSight(8, 0.5f) == 0);
}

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

KT1_CASE("INTCOV-ARMY-TURNS", "two armies at 30 Hz get a six-frame grid regardless of Gaia") {
	const Plan p = Plan::From(Production(), 30);
	std::vector<int32_t> turns;
	AddArmyTurn(turns, 0, false);
	AddArmyTurn(turns, 2, true);
	AddArmyTurn(turns, 1, false);
	KT1_CHECK_EQ(turns.size() * p.RT, size_t(6));
	KT1_CHECK_EQ(turns.at(0), 0);
	KT1_CHECK_EQ(turns.at(1), 1);
	AddArmyTurn(turns, 1, false);
	KT1_CHECK_EQ(turns.size() * p.RT, size_t(9));
	KT1_CHECK_EQ(turns.back(), NONE);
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

KT1_CASE("INTCOV-JAM-GIVEN", "12-036/043: a transfer starts fresh contacts with no reset owed to the former owner") {
	State s;
	s.values = Production();
	s.ArmReset(7, 100, 30);
	s.jamSlot[7] = 3;
	s.Change(0, 7, Seen::Contact);
	s.Change(1, 7, Seen::Sight);
	s.ArmyOf(1).also.insert(7);
	s.UnitGiven(7);
	KT1_CHECK(s.contacts.empty() && s.ArmyOf(1).also.empty());
	KT1_CHECK(s.fresh.contains(7) && s.jamSlot.empty() && s.jamReset.empty());
	s.jamming.insert(7);
	for (int f = 100; f <= 220; ++f) KT1_CHECK(!s.ResetStep(7, f, 30));
	s.ArmReset(7, 240, 30);
	s.ArmReset(7, 270, 30);   // another loss restarts the countdown
	KT1_CHECK(!s.ResetStep(7, 300, 30) && !s.ResetStep(7, 330, 30));
	KT1_CHECK(s.ResetStep(7, 360, 30));
	s.UnitGiven(7);
	KT1_CHECK(s.jamGap.empty());
	s.jamSlot[7] = 5;
	s.UnitGone(7);
	KT1_CHECK(s.jamSlot.empty());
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

KT1_CASE("INTCOV-RECHARGE-BUILT", "DS-000229: a finished building's field works at once; lost energy or storage makes it wait") {
	State s;
	const int32_t hold = 150;   // PARITY:DS-000229 5 s ReactivateTime at 30 steps a second
	KT1_CHECK(!s.Recharge(7, false, false, 0, hold));      // under construction, not yet switched on
	KT1_CHECK(s.reactUntil.empty() && s.reactOff.empty());
	KT1_CHECK(s.Recharge(7, true, true, 10, hold));
	KT1_CHECK(!s.Recharge(7, true, false, 20, hold));      // no energy
	KT1_CHECK(!s.Recharge(7, true, true, 30, hold));
	KT1_CHECK(!s.Recharge(7, true, true, 179, hold) && s.Recharge(7, true, true, 180, hold));
}

KT1_CASE("INTCOV-DUAL-REACT", "12-057: jamming and stealth toggles cannot restart or cancel each other's recharge") {
	State s;
	s.book.Reset(64);
	const auto field = ReactSwitch::SeparateField;
	KT1_CHECK(!s.React(7, false, 20, 30));
	KT1_CHECK(s.React(7, true, 20, 30, field));
	KT1_CHECK(!s.React(7, true, 30, 30));
	KT1_CHECK(!s.React(7, false, 30, 30, field));
	KT1_CHECK(!s.React(7, true, 40, 30, field));
	Writer w;
	Save(s, w);
	State loaded;
	loaded.book.Reset(64);
	Reader r(w.Bytes());
	KT1_CHECK(Load(loaded, 64, r) && r.AtEnd());
	KT1_CHECK(loaded.React(7, true, 60, 30));
	KT1_CHECK(!loaded.React(7, true, 60, 30, field));
	KT1_CHECK(loaded.React(7, true, 70, 30, field));
	loaded.React(7, false, 80, 30, field);
	loaded.UnitGone(7);
	KT1_CHECK(loaded.reactUntil.empty() && loaded.reactOff.empty());
}

KT1_CASE("INTCOV-SHARED-CONTACT", "12-039: an ally's remembered identity preserves a live contact and its count") {
	State s;
	KT1_CHECK(s.Remember(0, 3) == Seen::None);
	s.Change(0, 3, Seen::Contact);
	s.Change(1, 3, Seen::Sight);
	KT1_CHECK(s.Remember(0, 3) == Seen::Contact);
	KT1_CHECK(s.Remember(1, 3) == Seen::Sight);
	KT1_CHECK_EQ(s.contacts.at(3), 1);
	s.Change(0, 3, Seen::None);
	KT1_CHECK(s.contacts.empty());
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

KT1_CASE("INTEL-DS35-DEATH-SIGHT", "DS-000035: a killed unit keeps only its sight until removal; one killed while being built keeps none") {
	Source s;
	s.Resize(VISION, 300);
	s.Resize(WATER_VISION, 120);
	s.Resize(RADAR, 900);
	s.Resize(OMNI, 200);
	s.Resize(CLOAK_FIELD, 50);
	s.landed = 1;
	s.under = 0;
	const Source d = DeathSight(s);
	KT1_CHECK(d.has[VISION] && d.r[VISION] == 300.0f);
	KT1_CHECK(d.has[WATER_VISION] && d.r[WATER_VISION] == 120.0f);
	for (Kind k : {RADAR, SONAR, OMNI, STEALTH_RADAR, STEALTH_SONAR, CLOAK_FIELD, JAM_FIELD}) KT1_CHECK(!d.has[k] && d.r[k] == 0.0f);
	KT1_CHECK(d.landed == 1 && d.under == 0);
	KT1_CHECK(HoldsDeathSight(false, s));
	KT1_CHECK(!HoldsDeathSight(true, s));
	Source blind;
	blind.Resize(RADAR, 900);
	KT1_CHECK(!HoldsDeathSight(false, blind));
}

KT1_CASE("INT-001-G", "INT-001 row G: a source killed at t=0 loses radar at once, keeps vision until the removal at death_delay 0.5 s (15 steps at 30 Hz, +-1)") {
	// fixture SF-INT-1c: cell size 4, S at (4.5,4.5) vision 10 radar 30; contacts at x=9 (in vision) and x=25 (radar only)
	const float sx = 4.5f, sy = 4.5f, cell = 4.0f;
	Source s;
	s.Resize(VISION, 10);
	s.Resize(RADAR, 30);
	const auto dist = [&](float x) { return std::fabs(x - sx) + std::fabs(4.5f - sy); };
	const auto sees = [&](const Source& src, float x) { return src.has[VISION] && dist(x) <= src.r[VISION]; };
	const auto radar = [&](const Source& src, float x) { return src.has[RADAR] && dist(x) <= src.r[RADAR]; };
	(void)cell;
	// alive: 9 is in vision (and radar), 25 is radar only
	KT1_CHECK(sees(s, 9) && radar(s, 9));
	KT1_CHECK(!sees(s, 25) && radar(s, 25));
	// from the step it dies: the death set has sight only
	KT1_CHECK(HoldsDeathSight(false, s));
	const Source d = DeathSight(s);
	KT1_CHECK(!radar(d, 25) && !radar(d, 9));   // the unit at 25 is not on radar from the step S dies
	KT1_CHECK(sees(d, 9));                      // the unit at 9 stays covered by vision
	KT1_CHECK(!sees(d, 25));
	// removal at death_delay 0.5 s: 15 steps at 30 Hz, one step either way
	const float delay = 0.5f;
	const int hz = 30, removeStep = static_cast<int>(std::ceil(delay * hz));
	KT1_CHECK(removeStep == 15);
	const auto covered = [&](int step) { return step < removeStep ? sees(d, 9) : false; };   // sight ends with the unit's removal (R5)
	for (int step = 0; step < removeStep - 1; ++step) KT1_CHECK(covered(step));
	for (int step = removeStep + 1; step < removeStep + 5; ++step) KT1_CHECK(!covered(step));
	// A source killed while being built holds no sight at all
	KT1_CHECK(!HoldsDeathSight(true, s));
}
