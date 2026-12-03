/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Abilities core cases (LUA-FREE S15): spc_abilities.lua's and unit_cmd_upgrades.lua's sums, by hand from the Lua.

#include <string>

#include "Game/KT1/Core/Abilities/AbilitiesState.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Abilities;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::WalkIn;
using KT1::Core::Registry::WalkOut;
using KT1::Core::Registry::Writer;

State Set() {
	State s;
	s.names = {"ENG2", "ENG3", "POD"};
	s.sets.resize(1);
	Upgrade a, b;
	a.name = 1; a.slot = 0; a.healthAdd = 100; a.rate = 20.0f;
	b.name = 2; b.slot = 0; b.healthAdd = 300; b.rate = 40.0f; b.requires_ = 1; b.removes = {1, 2};
	s.sets[0] = {{1, a}, {2, b}};
	s.values.roles[ENG2] = 1;
	s.values.roles[ENG3] = 2;
	s.values.regen = 5;
	return s;
}
}

KT1_CASE("ABILITIES-UPGRADES", "an extending suite needs the one below, replaces it, and both go together (CMD-007 R2, CMD-008 R1)") {
	const State s = Set();
	Upgraded u;
	u.baseRate = 10;
	KT1_CHECK(s.CanInstall(u, 1) && !s.CanInstall(u, 2) && !s.CanInstall(u, 3));
	s.Install(u, *s.Find(u, 1));
	KT1_CHECK(!s.CanInstall(u, 1) && s.CanInstall(u, 2) && EffectsOf(s, u).healthAdd == 100.0f);
	s.Install(u, *s.Find(u, 2));
	KT1_CHECK(EffectsOf(s, u).healthAdd == 300.0f && EffectsOf(s, u).rate == 40.0f && EffectsOf(s, u).regen == 5.0f);
	s.Empty(u, *s.Find(u, 2));
	KT1_CHECK(u.installed.empty() && EffectsOf(s, u).rate == 10.0f);
}

KT1_CASE("ABILITIES-SACRIFICE", "the smaller of the two shares, never past 1 (SPC-007 R2, R3)") {
	KT1_CHECK(Sacrificed(0.25f, 100, 1000, 0.5f, 0.5f, 100, 1000) == 0.75f);
	KT1_CHECK(Sacrificed(0.25f, 100, 1000, 0.5f, 0.5f, 100, 2000) == 0.5f);
	KT1_CHECK(Sacrificed(0.75f, 100, 0, 1, 1, 100, 0) == 1.0f);
	KT1_CHECK(Sacrificed(0.25f, 100, 0, 1, 1, 0, 0) == 0.25f);
}

KT1_CASE("ABILITIES-WANT", "one drone an upgrade, never more than the carrier's count (SPC-016 R1)") {
	State s;
	s.defs.resize(2);
	s.defs[1].count = 2;
	Carrier c;
	c.def = 1;
	c.upgrades = 3;
	KT1_CHECK(s.Want(c) == 2);
	c.def = 0;
	KT1_CHECK(s.Want(c) == 3);
}

KT1_CASE("ABILITIES-SAVE", "a save that reads back to the same bytes; a cut one is refused") {
	State s = Set();
	s.defs.resize(2);
	s.defs[1].kind = Kind{1, 2, 3};
	s.stations[4].job = 0.5f;
	s.carriers[5].given[6] = {40, 7};
	s.units[8].task = TaskNow{};
	s.handing = std::vector<int32_t>{9};
	s.asks[1] = {2, 3, 4, 5, 0.5f};
	Writer w;
	WalkOut a(w);
	a(s);
	Reader r(w.Bytes());
	State t;
	WalkIn in(r);
	in(t);
	KT1_CHECK(in.Ok() && r.AtEnd());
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
