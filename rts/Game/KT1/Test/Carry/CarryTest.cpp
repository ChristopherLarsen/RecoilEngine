/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Carry core cases (LUA-FREE S13): spc_cargo.lua's and spc_staging.lua's books and sums, by hand from the Lua.

#include <string>

#include "Game/KT1/Core/Carry/CarryState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Carry;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;
}

KT1_CASE("CARRY-QUEUE", "a freed slot goes by band, then health, then fuel, then id (SPC-012 v13 R1)") {
	KT1_CHECK(Before({9, 0, 1.0f, 1.0f}, {1, 1, 0.1f, 0.1f}));
	KT1_CHECK(Before({9, 1, 0.5f, 1.0f}, {1, 1, 0.6f, 0.1f}));
	KT1_CHECK(Before({9, 1, 0.5f, 0.2f}, {1, 1, 0.5f, 0.3f}));
	KT1_CHECK(Before({1, 1, 0.5f, 0.2f}, {9, 1, 0.5f, 0.2f}));
	KT1_CHECK(!Before({1, 1, 0.5f, 0.2f}, {1, 1, 0.5f, 0.2f}));
}

KT1_CASE("CARRY-TIMES", "load spacing past its list repeats the last gap; load time is the line through the two points") {
	const std::vector<float> sp{0, 2, 5};
	KT1_CHECK(SpacingAt(sp, 2) == 2.0f);
	KT1_CHECK(SpacingAt(sp, 5) == 11.0f);
	KT1_CHECK(LoadTimeAt({3, 7}, 10) == 3.0f);
	KT1_CHECK(LoadTimeAt({3, 7}, 20) == 5.0f);
	KT1_CHECK(FramesOf(0.5f, 10) == 5);
}

KT1_CASE("CARRY-SLOTS", "the lowest slot no other occupant has; a dead unit leaves every book") {
	State s;
	s.occupants[1] = {10, 11, 12};
	s.slotOf = {{10, 1}, {11, 3}};
	KT1_CHECK(s.FreeSlot(1, 12) == 2);
	s.stored[5] = {20, 21};
	s.carrierOf = {{20, 5}, {21, 5}};
	s.ForgetCargo(20);
	KT1_CHECK(s.StoredCount(5) == 1 && s.carrierOf.count(20) == 0);
	s.ForgetCargo(5);
	KT1_CHECK(s.StoredCount(5) == 0);
}

KT1_CASE("CARRY-REPAIR", "a repair near full health asks only for what the unsettled requests leave (review 2026-11-25 #14)") {
	State s;
	KT1_CHECK(s.RepairPart(7, 90, 100, 5) == 1.0f);
	s.Asked(7, 8);
	KT1_CHECK(s.RepairPart(7, 90, 100, 4) == 0.5f);
	s.Settled({7, 80, 1, 100}, 10);
	KT1_CHECK(s.repPend.empty());
}

KT1_CASE("CARRY-SAVE", "a save that reads back to the same bytes; a cut one is refused") {
	State s;
	s.defs.resize(3);
	s.defs[1].storage = 4.0f;
	s.defs[2].spacing = {0, 1};
	s.stored[5] = {20};
	s.refused[3] = {1, 2};
	s.emptied[8][2] = 1.5f;
	s.callDue.push_back({4, 5});
	s.asks[1] = {7, 1, 1, 2};
	s.launching[5].hasZ = true;
	Writer w;
	Save(s, w);
	Reader r(w.Bytes());
	State t;
	KT1_CHECK(Load(t, 100, r) && r.AtEnd());
	Writer again;
	Save(t, again);
	KT1_CHECK(again.Bytes() == w.Bytes());
	const std::string half = w.Bytes().substr(0, w.Bytes().size() / 2);
	Reader cut(half);
	State u;
	KT1_CHECK(!Load(u, 100, cut));
}
