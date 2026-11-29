/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OwnPass core cases (LUA-FREE H06 part 2): the per-id flags of the units still held and the unpulled pairs, saved and
// loaded into a fresh state, write the same bytes; an id no longer held comes back reset; another unit limit, bad ids and a
// cut chunk are refused.

#include <string>
#include <vector>

#include "Game/KT1/Core/OwnPass/OwnPassState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using KT1::Core::OwnPass::State;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

constexpr size_t UNITS = 64;

// three units seen, one of them since gone (id 9: not held), two pairs waiting for the gadget's pull
State Busy(std::vector<char>& held) {
	State s;
	s.Grow(UNITS);
	held.assign(UNITS, 0);
	s.moveRead[3] = 1; s.movingAt[3] = 120; held[3] = 1;          // a moving heavy
	s.isOpen[5] = 1; s.movingAt[5] = 90; held[5] = 1;             // a light held open
	s.moveRead[9] = 1; s.isOpen[9] = 1; s.movingAt[9] = 100;      // gone since the last frame
	held[40] = 1;                                                // standing, never moved
	s.events = {5, 3, 40, 3};
	return s;
}

std::string Saved(const State& s, const std::vector<char>& held) {
	Writer w;
	s.Save(w, held);
	return w.Bytes();
}

} // namespace

KT1_CASE("OWNP-SAVE-ROUNDTRIP", "a loaded OwnPass state writes the same bytes; held ids come back, others reset") {
	std::vector<char> held;
	const State a = Busy(held);
	const std::string bytes = Saved(a, held);

	State b;
	std::vector<int32_t> ids;
	Reader r(bytes);
	KT1_CHECK(b.Load(r, UNITS, ids));
	KT1_CHECK(r.Ok() && r.AtEnd());
	KT1_CHECK(b.Size() == UNITS);
	KT1_CHECK((ids == std::vector<int32_t>{3, 5, 40}));
	KT1_CHECK(b.moveRead[3] == 1 && b.movingAt[3] == 120 && b.isOpen[5] == 1 && b.movingAt[5] == 90);
	KT1_CHECK(b.moveRead[9] == 0 && b.isOpen[9] == 0 && b.movingAt[9] == -1);   // not held: as Reset would make it
	KT1_CHECK((b.events == std::vector<int32_t>{5, 3, 40, 3}));

	std::vector<char> heldB(UNITS, 0);
	for (const int32_t id : ids) heldB[id] = 1;
	KT1_CHECK(Saved(b, heldB) == bytes);
}

KT1_CASE("OWNP-SAVE-EMPTY", "a state saved before the rule's first frame loads back empty") {
	const State a;
	const std::string bytes = Saved(a, {});
	State b = [] { std::vector<char> h; return Busy(h); }();
	std::vector<int32_t> ids;
	Reader r(bytes);
	KT1_CHECK(b.Load(r, UNITS, ids));
	KT1_CHECK(b.Size() == 0 && b.events.empty() && ids.empty());
}

KT1_CASE("OWNP-SAVE-REFUSE", "another unit limit, an event id past the limit and a cut chunk are refused") {
	std::vector<char> held;
	State a = Busy(held);
	const std::string bytes = Saved(a, held);
	std::vector<int32_t> ids;

	State other;
	Reader r1(bytes);
	KT1_CHECK(!other.Load(r1, UNITS * 2, ids));

	a.events.push_back(static_cast<int32_t>(UNITS));
	a.events.push_back(3);
	const std::string badEvent = Saved(a, held);
	State bad;
	Reader r2(badEvent);
	KT1_CHECK(!bad.Load(r2, UNITS, ids));

	const std::string half = bytes.substr(0, bytes.size() - 3);
	State cut;
	Reader r3(half);
	KT1_CHECK(!cut.Load(r3, UNITS, ids) || !r3.Ok());
}
