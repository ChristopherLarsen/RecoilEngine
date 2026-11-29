/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Builders core cases (LUA-FREE H06 part 2): the factory defs the gadget pushed once, saved and loaded into a fresh
// state, come back and write the same bytes; another def count, a def id past the defs and a cut chunk are refused.

#include <string>
#include <vector>

#include "Game/KT1/Core/Builders/BuildersState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using KT1::Core::Builders::State;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

constexpr size_t DEFS = 40;

std::string Saved(const State& s) {
	Writer w;
	s.Save(w);
	return w.Bytes();
}

} // namespace

KT1_CASE("BLDR-SAVE-ROUNDTRIP", "loaded factory defs come back and write the same bytes") {
	State a;
	a.Reset(DEFS);
	a.SetFactories({12, 3, 40, 99, -1});   // 99 and -1 are not defs: ignored, as the Lua call did
	const std::string bytes = Saved(a);

	State b;
	b.Reset(DEFS);
	b.SetFactories({5});   // a fresh state that held something: the load replaces it
	Reader r(bytes);
	KT1_CHECK(b.Load(r));
	KT1_CHECK(r.Ok() && r.AtEnd());
	KT1_CHECK(b.IsFactory(3) && b.IsFactory(12) && b.IsFactory(40));
	KT1_CHECK(!b.IsFactory(5) && !b.IsFactory(0) && !b.IsFactory(99));
	KT1_CHECK(Saved(b) == bytes);
}

KT1_CASE("BLDR-SAVE-REFUSE", "another def count, a def id past the defs and a cut chunk are refused") {
	State a;
	a.Reset(DEFS);
	a.SetFactories({3, 12});
	const std::string bytes = Saved(a);

	State other;
	other.Reset(DEFS + 1);
	Reader r1(bytes);
	KT1_CHECK(!other.Load(r1));

	Writer w;
	w.U32(static_cast<uint32_t>(DEFS + 1));
	w.U32(1);
	w.I32(static_cast<int32_t>(DEFS + 1));
	const std::string pastDefs = w.Bytes();
	State bad;
	bad.Reset(DEFS);
	Reader r2(pastDefs);
	KT1_CHECK(!bad.Load(r2));

	const std::string half = bytes.substr(0, bytes.size() - 1);
	State cut;
	cut.Reset(DEFS);
	Reader r3(half);
	KT1_CHECK(!cut.Load(r3) || !r3.Ok());
}
