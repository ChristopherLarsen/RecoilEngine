/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Plants core cases (LUA-FREE H06 part 2): the two probes' unpulled contacts, saved and loaded into a fresh state, come
// back in order and write the same bytes; a unit or feature id past its limit and a cut chunk are refused.

#include <string>
#include <vector>

#include "Game/KT1/Core/Plants/PlantsState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using KT1::Core::Plants::State;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

constexpr size_t UNITS = 64, FEATURES = 128;

// contacts of both probes since their last pulls
State Busy() {
	State s;
	s.Push(1, 4, 17);
	s.Push(1, 4, 21);
	s.Push(2, 9, 100);
	s.Push(1, 30, 17);
	return s;
}

std::string Saved(const State& s) {
	Writer w;
	s.Save(w);
	return w.Bytes();
}

} // namespace

KT1_CASE("PLNT-SAVE-ROUNDTRIP", "loaded Plants queues come back in order and write the same bytes") {
	const State a = Busy();
	const std::string bytes = Saved(a);

	State b;
	b.Push(2, 1, 1);   // a fresh state that held something: the load replaces it
	Reader r(bytes);
	KT1_CHECK(b.Load(r, UNITS, FEATURES));
	KT1_CHECK(r.Ok() && r.AtEnd());
	KT1_CHECK((b.events[0] == std::vector<int32_t>{4, 17, 4, 21, 30, 17}));
	KT1_CHECK((b.events[1] == std::vector<int32_t>{9, 100}));
	KT1_CHECK(Saved(b) == bytes);
}

KT1_CASE("PLNT-SAVE-REFUSE", "a unit or feature id past its limit, or a cut chunk, is refused") {
	const std::string bytes = Saved(Busy());
	State units;
	Reader r1(bytes);
	KT1_CHECK(!units.Load(r1, 30, FEATURES));   // unit 30 is past a limit of 30
	State features;
	Reader r2(bytes);
	KT1_CHECK(!features.Load(r2, UNITS, 100));  // feature 100 is past a limit of 100
	const std::string half = bytes.substr(0, bytes.size() - 2);
	State cut;
	Reader r3(half);
	KT1_CHECK(!cut.Load(r3, UNITS, FEATURES) || !r3.Ok());
}
