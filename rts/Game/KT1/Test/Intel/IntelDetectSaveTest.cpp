/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Intel/IntelDetectState.h, engine-free (LUA-FREE H06 part 2): rule Intel's state saved and loaded into a fresh one writes
// the same bytes and holds the same values; a cut chunk or a state code the rule never makes is refused and changes nothing.

#include "../KT1Test.h"

#include <string>

#include "Game/KT1/Core/Intel/IntelDetectState.h"

using namespace KT1::Core::IntelDetect;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

namespace {
	constexpr int UNITS = 100;   // the unit limit of these cases

	std::string Saved(const State& s) {
		Writer w;
		Save(s, w);
		return w.Bytes();
	}

	// what int_coverage handed it (rules, defs, groups, a turn, unit flags) and pair states of two armies, one grown past the limit
	State Busy() {
		State s;
		s.rules = RulesT{true, true, false, true, 48.5f, 3};
		s.turns = true;
		s.turn = 1;
		s.defs.assign(5, Def{});
		s.defs[2] = Def{true, false, true};
		s.defs[4] = Def{false, true, true, true, true, true};
		s.recs.assign(UNITS, UnitRec{});
		s.recs[7] = UnitRec{true, 1, true, false};
		s.recs[42] = UnitRec{true, 0, false, true};
	s.defs[4].reactSteps = 150;
		Army& a0 = s.armies[0];
		a0.group = {0, 2};
		a0.st.assign(UNITS, St{});
		a0.st[7] = St{ST_SEEN, true, true, CH_RADAR | CH_SONAR | CH_OMNI | CH_VISION, 30};
		Army& a2 = s.armies[2];
		a2.group = {2, 0};
		a2.st.assign(UNITS + 20, St{});
		a2.st[42] = St{ST_CONTACT, false, true, CH_RADAR, 12};
		a2.st[99] = St{ST_NONE, false, true, 0, 5};
		return s;
	}

	// a fresh rule after Start: every unit's record new, no army yet
	State Started() {
		State s;
		s.recs.assign(UNITS, UnitRec{});
		return s;
	}
}

KT1_CASE("INTDET-CHANNELS", "12-048: a contact retained by sonar cannot borrow radar's trail or trigger another contact event") {
	St ship;
	KT1_CHECK(ship.Update(ST_CONTACT, false, CH_RADAR | CH_SONAR, 10));
	KT1_CHECK(ship.Has(CH_RADAR) && ship.Has(CH_SONAR) && !ship.Has(CH_OMNI));
	KT1_CHECK(!ship.Update(ST_CONTACT, false, CH_SONAR, 20));
	KT1_CHECK(ship.frame == 10 && !ship.Has(CH_RADAR) && ship.Has(CH_SONAR));
	KT1_CHECK(!ship.Update(ST_CONTACT, false, CH_OMNI, 30));   // an ally's omni
	KT1_CHECK(!ship.Has(CH_RADAR) && !ship.Has(CH_SONAR) && ship.Has(CH_OMNI));
	KT1_CHECK(ship.Update(ST_SEEN, true, CH_VISION | CH_RADAR, 40));
	KT1_CHECK(ship.Update(ST_SEEN, false, CH_WATER, 50));
	KT1_CHECK(ship.Has(CH_WATER) && !ship.Has(CH_VISION) && !ship.Has(CH_RADAR));
	KT1_CHECK(ship.Update(ST_NONE, false, 0, 60));
	KT1_CHECK(!ship.Has(CH_WATER) && ship.channels == 0);
}

KT1_CASE("INTDET-SAVE", "save, load into a fresh state: the same bytes and the same rules, records and pair states") {
	const State s = Busy();
	const std::string first = Saved(s);
	State loaded = Started();
	Reader in(first);
	KT1_CHECK(Load(loaded, in));
	KT1_CHECK(in.Ok() && in.AtEnd());
	KT1_CHECK(Saved(loaded) == first);
	KT1_CHECK(loaded.rules.exact && loaded.rules.losVerify && !loaded.rules.sonarShips);
	KT1_CHECK_EQ(loaded.rules.cell, 48.5f);
	KT1_CHECK_EQ(loaded.rules.rate, 3);
	KT1_CHECK(loaded.turns);
	KT1_CHECK_EQ(loaded.turn, 1);
	KT1_CHECK_EQ(loaded.defs.size(), size_t(5));
	KT1_CHECK(loaded.defs[4].jam && loaded.defs[4].canMove && !loaded.defs[4].floater && loaded.defs[4].hover && loaded.defs[4].layered && loaded.defs[4].radarStealth && !loaded.defs[2].radarStealth && !loaded.defs[2].hover);
	KT1_CHECK(loaded.recs[42].fake && loaded.recs[42].seen);
	KT1_CHECK_EQ(loaded.recs[42].ally, 0);
	KT1_CHECK_EQ(loaded.defs[4].reactSteps, 150);
	KT1_CHECK_EQ(loaded.armies.size(), size_t(2));
	KT1_CHECK_EQ(loaded.armies[2].st.size(), size_t(UNITS + 20));
	KT1_CHECK_EQ(loaded.armies[2].group[0], 2);
	KT1_CHECK_EQ(loaded.armies[2].st[42].frame, 12);
	KT1_CHECK_EQ(loaded.armies[0].st[7].channels, CH_RADAR | CH_SONAR | CH_OMNI | CH_VISION);
	KT1_CHECK(loaded.armies[2].st[42].Has(CH_RADAR) && !loaded.armies[2].st[42].Has(CH_SONAR));
	KT1_CHECK(loaded.armies[2].st[99].set && loaded.armies[2].st[99].now == ST_NONE);
	KT1_CHECK(!loaded.armies[0].st[8].set);
}

KT1_CASE("INTDET-SAVE-V4", "12-048: a v4 contact loads without assuming which sensor saw it") {
	State old;
	old.armies[0].st.push_back(St{ST_CONTACT, false, true, CH_RADAR, 20});
	std::string bytes = Saved(old);
	bytes.pop_back();   // v4 omitted the trailing channel byte on this sole saved pair
	Reader r(bytes);
	State loaded;
	KT1_CHECK(Load(loaded, r, 4) && r.AtEnd());
	auto& ship = loaded.armies.at(0).st.at(0);
	KT1_CHECK(ship.now == ST_CONTACT && ship.frame == 20 && !ship.Has(CH_RADAR));
	KT1_CHECK(!ship.Update(ST_CONTACT, false, CH_SONAR, 25) && ship.Has(CH_SONAR));
}

KT1_CASE("INTDET-SAVE-V5", "DS-000229: a v5 save loads with its own stealth working and no wait running") {
	State old;
	old.defs.assign(1, Def{});
	old.defs[0].radarStealth = true;
	old.recs.assign(1, UnitRec{true, 1, true, false});
	std::string bytes = Saved(old);
	const size_t armies = 4, recs = 4 + 4 + (4 + 7);   // the last count; two counts, then one index and record
	bytes.erase(bytes.size() - armies - recs - 4, 4);
	Reader r(bytes);
	State loaded;
	KT1_CHECK(Load(loaded, r, 5) && r.AtEnd());
	KT1_CHECK(loaded.defs.size() == 1 && loaded.defs[0].radarStealth && loaded.defs[0].reactSteps == 0);
	KT1_CHECK(loaded.recs.size() == 1 && loaded.recs[0].seen && loaded.recs[0].ally == 1 && loaded.recs[0].cloak);
}

KT1_CASE("INTDET-SAVE-V6", "IN5: a v6 save's own stealth wait is read and left out; the wait is IntelFacts' now") {
	State old;
	old.defs.assign(1, Def{});
	old.defs[0].reactSteps = 150;
	old.recs.assign(1, UnitRec{true, 1, true, false});
	std::string bytes = Saved(old);
	bytes.insert(bytes.size() - 4, std::string(8, 1));   // v6: the switch last seen and the wait's end, after the one record
	Reader r(bytes);
	State loaded;
	KT1_CHECK(Load(loaded, r, 6) && r.AtEnd());
	KT1_CHECK(loaded.defs[0].reactSteps == 150 && loaded.recs[0].seen && loaded.recs[0].ally == 1);
	KT1_CHECK(Saved(loaded) == Saved(old));
}

KT1_CASE("INTDET-SAVE-REFUSE", "a cut chunk or a state code the rule never makes is refused and the state is left as it was") {
	const std::string bytes = Saved(Busy());
	State other = Started();
	other.turn = 4;
	const std::string before = Saved(other);
	for (const size_t keep : {bytes.size() - 1, bytes.size() / 2, size_t(3)}) {
		const std::string cut = bytes.substr(0, keep);
		Reader bad(cut);
		KT1_CHECK(!Load(other, bad));
		KT1_CHECK(Saved(other) == before);
	}
	State odd = Busy();
	odd.armies[0].st[7].now = 3;
	const std::string oddBytes = Saved(odd);
	Reader bad(oddBytes);
	KT1_CHECK(!Load(other, bad));
	KT1_CHECK(Saved(other) == before);
	odd = Busy();
	odd.armies[0].st[7].channels = 0x80;
	const std::string badFlags = Saved(odd);
	Reader corrupt(badFlags);
	KT1_CHECK(!Load(other, corrupt));
	KT1_CHECK(Saved(other) == before);
}
