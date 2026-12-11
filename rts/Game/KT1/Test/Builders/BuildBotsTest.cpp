/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Builders core cases (10-028, Cybran build bots): the bot count definition, which slots need a (re)spawn, and
// the extended saved state (factory defs, bot defs and per-builder slots) round-tripping byte for byte.

#include <string>
#include <vector>

#include "Game/KT1/Core/Builders/BuildersState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using KT1::Core::Builders::BotCount;
using KT1::Core::Builders::SlotsToSpawn;
using KT1::Core::Builders::State;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

constexpr size_t DEFS = 40;

std::string Saved(const State& s) {
	Writer w;
	s.Save(w);
	return w.Bytes();
}

State Filled() {
	State a;
	a.Reset(DEFS);
	a.SetFactories({3, 12});
	a.defs[3] = {12, 7, true};
	a.defs[12] = {0, 9, true};
	auto& b = a.builders[9];
	b.slots = {21, -1, 33};
	b.total = 3;
	b.guardTarget = 44;
	b.returnAt = 123;
	b.nextCheck = 130;
	b.killAt = -1;
	b.threshold = 0.35f;
	b.returning = true;
	a.botOwner[21] = 9;
	a.botOwner[33] = 9;
	return a;
}

} // namespace

KT1_CASE("BLDR-BOTS-COUNT", "the override wins; otherwise ceil((10.5 + rate) / 15.5) capped at 10 (10-028)") {
	KT1_CHECK_EQ(BotCount(3, 56.0f), 3);
	KT1_CHECK_EQ(BotCount(0, 5.0f), 1);
	KT1_CHECK_EQ(BotCount(0, 10.0f), 2);
	KT1_CHECK_EQ(BotCount(0, 1000.0f), 10);
	KT1_CHECK_EQ(BotCount(12, 0.0f), 12);
	KT1_CHECK_EQ(BotCount(1000000, 5.0f), 32);   // an absurd override is clamped to the cap, never trusted
}

KT1_CASE("BLDR-BOTS-SLOTS", "only the dead and missing slots spawn; a live slot is reused (10-028)") {
	const std::vector<bool> alive = {true, false};
	KT1_CHECK(SlotsToSpawn(alive, 3) == std::vector<int32_t>({1, 2}));
	KT1_CHECK(SlotsToSpawn(std::vector<bool>({true, true, true}), 3).empty());
	KT1_CHECK(SlotsToSpawn(std::vector<bool>(), 2) == std::vector<int32_t>({0, 1}));
	KT1_CHECK(SlotsToSpawn(alive, 0).empty());
}

KT1_CASE("BLDR-BOTS-SAVE", "the extended state comes back and writes the same bytes; a cut chunk and an oversized bot total are refused (10-028)") {
	const State a = Filled();
	const std::string bytes = Saved(a);

	State b;
	b.Reset(DEFS);
	Reader r(bytes);
	KT1_CHECK(b.Load(r));
	KT1_CHECK(r.Ok() && r.AtEnd());
	KT1_CHECK(b.IsFactory(3) && b.IsFactory(12) && !b.IsFactory(5));
	KT1_CHECK(b.defs[3].botTotal == 12 && b.defs[3].botDefId == 7 && b.defs[3].botEnabled);
	KT1_CHECK(b.defs[12].botTotal == 0 && b.defs[12].botDefId == 9 && b.defs[12].botEnabled);
	KT1_CHECK(!b.defs[5].botEnabled && b.defs[5].botDefId == 0);
	const auto& bb = b.builders.at(9);
	KT1_CHECK(bb.slots == std::vector<int32_t>({21, -1, 33}));
	KT1_CHECK(bb.total == 3 && bb.guardTarget == 44 && bb.returnAt == 123 && bb.nextCheck == 130 && bb.killAt == -1);
	KT1_CHECK(bb.threshold == 0.35f && bb.returning);
	KT1_CHECK(b.botOwner.at(21) == 9 && b.botOwner.at(33) == 9 && b.botOwner.size() == 2);
	KT1_CHECK(Saved(b) == bytes);

	const std::string half = bytes.substr(0, bytes.size() - 1);
	State cut;
	cut.Reset(DEFS);
	Reader r2(half);
	KT1_CHECK(!cut.Load(r2) || !r2.Ok());

	State huge;   // a total past the cap, with that many slots: GameFrame would attempt that many spawns a frame
	huge.Reset(DEFS);
	auto& hb = huge.builders[9];
	hb.total = 100000;
	hb.slots.assign(100000, -1);
	const std::string hugeBytes = Saved(huge);
	State refused;
	refused.Reset(DEFS);
	Reader r3(hugeBytes);
	KT1_CHECK(!refused.Load(r3));
}
