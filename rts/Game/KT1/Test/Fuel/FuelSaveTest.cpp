/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Fuel core cases (LUA-FREE H06 part 2): the tanks of the aircraft still held, the unpulled events and the low-fuel
// default, saved and loaded into a fresh state, come back bit for bit and write the same bytes; an id no longer held comes
// back reset; another unit limit, a bad event and a cut chunk are refused.

#include <cstring>
#include <string>
#include <vector>

#include "Game/KT1/Core/Fuel/FuelState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using KT1::Core::Fuel::State;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

constexpr size_t UNITS = 64;

bool SameBits(float a, float b) { return std::memcmp(&a, &b, sizeof a) == 0; }

// three aircraft tracked, one since gone (id 8: not held); one docked, one empty; events waiting; the gadget's low default
State Busy(std::vector<char>& held) {
	State s;
	s.lowDefault = 0.25f;
	s.Grow(UNITS);
	held.assign(UNITS, 0);
	s.Begin(2, 60.0f); held[2] = 1;
	s.fuel[2] = 60.0f - 1.0f / 3.0f;   // burnt a few frames: a value with all its bits
	s.sent[2] = 60.0f;
	s.Begin(7, 40.0f); held[7] = 1;
	s.mult[7] = 1.5f;
	s.Begin(8, 40.0f);
	s.Begin(33, 30.0f); held[33] = 1;
	s.fuel[33] = 0.0f;
	s.empty[33] = 1;
	s.Push(4, 2, s.fuel[2]);
	s.Push(1, 33, 0.0f);
	s.Push(3, 2, s.fuel[2]);
	return s;
}

std::string Saved(const State& s, const std::vector<char>& held) {
	Writer w;
	s.Save(w, held);
	return w.Bytes();
}

} // namespace

KT1_CASE("FUEL-SAVE-ROUNDTRIP", "a loaded Fuel state writes the same bytes; held tanks come back bit for bit, others reset") {
	std::vector<char> held;
	const State a = Busy(held);
	const std::string bytes = Saved(a, held);

	State b;
	std::vector<int32_t> ids;
	Reader r(bytes);
	KT1_CHECK(b.Load(r, UNITS, ids));
	KT1_CHECK(r.Ok() && r.AtEnd());
	KT1_CHECK((ids == std::vector<int32_t>{2, 7, 33}));
	KT1_CHECK(SameBits(b.lowDefault, 0.25f));
	KT1_CHECK(SameBits(b.fuel[2], a.fuel[2]) && SameBits(b.sent[2], 60.0f) && SameBits(b.mult[2], -1.0f));
	KT1_CHECK(SameBits(b.mult[7], 1.5f) && b.empty[33] == 1 && SameBits(b.fuel[33], 0.0f));
	KT1_CHECK(SameBits(b.fuel[8], 0.0f) && SameBits(b.sent[8], -1.0f) && SameBits(b.mult[8], -1.0f));   // not held: reset
	KT1_CHECK(b.events.size() == a.events.size());
	for (size_t i = 0; i < a.events.size() && i < b.events.size(); ++i) KT1_CHECK(SameBits(b.events[i], a.events[i]));

	std::vector<char> heldB(UNITS, 0);
	for (const int32_t id : ids) heldB[id] = 1;
	KT1_CHECK(Saved(b, heldB) == bytes);
}

KT1_CASE("FUEL-SAVE-REFUSE", "another unit limit, a bad event kind or unit, a negative tank and a cut chunk are refused") {
	std::vector<char> held;
	const State a = Busy(held);
	const std::string bytes = Saved(a, held);
	std::vector<int32_t> ids;

	State other;
	Reader r1(bytes);
	KT1_CHECK(!other.Load(r1, UNITS / 2, ids));

	State kind = a;
	kind.events.push_back(9.0f); kind.events.push_back(2.0f); kind.events.push_back(1.0f);
	const std::string badKind = Saved(kind, held);
	State b1;
	Reader r2(badKind);
	KT1_CHECK(!b1.Load(r2, UNITS, ids));

	State unit = a;
	unit.events.push_back(4.0f); unit.events.push_back(2.5f); unit.events.push_back(1.0f);
	const std::string badUnit = Saved(unit, held);
	State b2;
	Reader r3(badUnit);
	KT1_CHECK(!b2.Load(r3, UNITS, ids));

	State tank = a;
	tank.fuel[7] = -1.0f;
	const std::string badTank = Saved(tank, held);
	State b3;
	Reader r4(badTank);
	KT1_CHECK(!b3.Load(r4, UNITS, ids));

	const std::string half = bytes.substr(0, bytes.size() / 2);
	State cut;
	Reader r5(half);
	KT1_CHECK(!cut.Load(r5, UNITS, ids) || !r5.Ok());
}
