/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OrderRules core cases (LUA-FREE H06 part 2): the guard state of the units still held and what the game handed over,
// saved and loaded into a fresh state, come back bit for bit in their old slots and write the same bytes; a unit no
// longer held is left out; a state that is not fresh, another unit limit, a bad list and a cut chunk are refused.

#include <cstring>
#include <string>
#include <vector>

#include "Game/KT1/Core/OrderRules/OrderRulesSave.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using namespace KT1::Core::OrderRules;
using KT1::Core::DenseIndex;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

constexpr int32_t UNITS = 64;
constexpr int32_t DEFS = 5;

bool SameBits(float a, float b) { return std::memcmp(&a, &b, sizeof a) == 0; }

// units 9, 3, 40, 12 tracked (slot order not id order; 12 since gone: not held); a lander, a pending trim and set-down
void Busy(State& s, Handed& h, std::vector<char>& held) {
	s.Init(UNITS);
	held.assign(UNITS, 0);
	for (const int32_t id : {9, 3, 40, 12}) s.Track(id);
	held[9] = held[3] = held[40] = 1;
	const auto s9 = s.SlotOf(9), s3 = s.SlotOf(3), s40 = s.SlotOf(40);
	s.reissuing[s9] = (uint64_t(1) << 63) | 5;
	s.reclaim[s3] = {true, 1201, 1190};
	s.idleAir[s40] = {true, 1};
	s.unload[s9] = {true, 100.0f / 3.0f, 2048.25f};
	s.transfer[s3] = {true, 2, 1, 3};
	s.landers.Insert(40);
	s.landers.Insert(12);
	s.transfers.Insert(3);
	h.atPlace = true;
	h.rowCount = 7;
	h.passing[4] = 2;
	h.pickupReach = {0.0f, 0.0f, 96.5f, 0.0f};
	h.shortOrderMu = 0.5f; h.goalCellMu = 1.25f; h.restShortMu = 1.0f / 3.0f; h.reclaimLatencyS = 0.4f;
}

std::string Saved(const State& s, const std::vector<char>& held, const Handed& h) {
	Writer w;
	Save(s, held, h, w);
	return w.Bytes();
}

bool LoadInto(const std::string& bytes, int32_t units = UNITS) {
	State s;
	s.Init(units);
	Handed h;
	std::vector<int32_t> ids;
	Reader r(bytes);
	return Load(s, h, r, DEFS, ids) && r.AtEnd();
}

} // namespace

KT1_CASE("ORDR-SAVE-ROUNDTRIP", "a loaded OrderRules state writes the same bytes; held units come back in their old slots") {
	State a;
	Handed ha;
	std::vector<char> held;
	Busy(a, ha, held);
	const std::string bytes = Saved(a, held, ha);

	State b;
	b.Init(UNITS);
	Handed hb;
	std::vector<int32_t> ids;
	Reader r(bytes);
	KT1_CHECK(Load(b, hb, r, DEFS, ids));
	KT1_CHECK(r.Ok() && r.AtEnd());
	KT1_CHECK((ids == std::vector<int32_t>{3, 9, 40}));
	KT1_CHECK(b.SlotOf(9) == a.SlotOf(9) && b.SlotOf(3) == a.SlotOf(3) && b.SlotOf(40) == a.SlotOf(40));
	KT1_CHECK(b.SlotOf(12) == DenseIndex::NONE);   // not held: left out
	KT1_CHECK(b.reissuing[b.SlotOf(9)] == a.reissuing[a.SlotOf(9)]);
	KT1_CHECK(b.Reissuing(9, 63) && b.Reissuing(9, 2) && !b.Reissuing(9, 1));
	const ReclaimStill& c = b.reclaim[b.SlotOf(3)];
	KT1_CHECK(c.seen && c.last == 1201 && c.since == 1190);
	KT1_CHECK(b.idleAir[b.SlotOf(40)].held && b.idleAir[b.SlotOf(40)].mode == 1);
	const UnloadPending& u = b.unload[b.SlotOf(9)];
	KT1_CHECK(u.active && SameBits(u.x, 100.0f / 3.0f) && SameBits(u.z, 2048.25f));
	const TransferPending& t = b.transfer[b.SlotOf(3)];
	KT1_CHECK(t.active && t.team == 2 && t.keep == 1 && t.tries == 3);
	KT1_CHECK(b.landers.Size() == 1 && b.landers.Contains(40));
	KT1_CHECK(b.transfers.Size() == 1 && b.transfers.Contains(3));
	KT1_CHECK(hb.atPlace && hb.rowCount == 7 && hb.passing[4] == 2 && hb.passing[0] == 0);
	KT1_CHECK(hb.pickupReach.size() == 4 && SameBits(hb.pickupReach[2], 96.5f));
	KT1_CHECK(SameBits(hb.restShortMu, 1.0f / 3.0f) && SameBits(hb.reclaimLatencyS, 0.4f) && SameBits(hb.shortOrderMu, 0.5f));

	std::vector<char> heldB(UNITS, 0);
	for (const int32_t id : ids) heldB[id] = 1;
	KT1_CHECK(Saved(b, heldB, hb) == bytes);
}

KT1_CASE("ORDR-SAVE-REFUSE", "a used state, another unit limit, a list id not tracked, too many defs and a cut chunk are refused") {
	State a;
	Handed ha;
	std::vector<char> held;
	Busy(a, ha, held);
	const std::string bytes = Saved(a, held, ha);
	KT1_CHECK(LoadInto(bytes));

	{   // not a fresh Init
		State s;
		s.Init(UNITS);
		s.Track(1);
		Handed h;
		std::vector<int32_t> ids;
		Reader r(bytes);
		KT1_CHECK(!Load(s, h, r, DEFS, ids));
	}
	KT1_CHECK(!LoadInto(bytes, UNITS * 2));   // another unit limit

	{   // a lander that is not tracked: 12 held in the list but its record left out
		std::vector<char> listOnly = held;
		State s;
		Handed h;
		std::vector<char> unused;
		Busy(s, h, unused);
		s.Forget(12);
		s.landers.Insert(12);
		listOnly[12] = 1;
		KT1_CHECK(!LoadInto(Saved(s, listOnly, h)));
	}
	{   // a def list longer than the defs
		Handed h = ha;
		h.pickupReach.assign(DEFS + 2, 1.0f);
		KT1_CHECK(!LoadInto(Saved(a, held, h)));
	}
	for (size_t cut = 0; cut < bytes.size(); ++cut) {   // every cut chunk
		if (LoadInto(bytes.substr(0, cut))) {
			KT1_CHECK_MSG(false, "a chunk cut short was read");
			break;
		}
	}
}
