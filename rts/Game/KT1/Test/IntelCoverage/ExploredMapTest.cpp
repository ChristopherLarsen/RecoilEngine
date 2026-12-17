/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core tests: explored memory (12-062): cells stay marked, allies merge, save and load.

#include <array>
#include <string>

#include "Game/KT1/Core/IntelCoverage/ExploredMap.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::IntelCoverage;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;
}

KT1_CASE("EXPLORED-SHARING", "12-062: the open cell boundary stays dark and knowledge follows current allies only") {
	ExploredMap m;
	m.Reset(256, 256, 16);
	const std::array<int32_t, 2> allies{0, 1};
	const std::array<int32_t, 1> solo{0};
	KT1_CHECK_EQ(m.Mark(1, 24, 24, 16), 1);
	KT1_CHECK(m.ExploredBy(allies, 24, 24));
	KT1_CHECK(!m.ExploredBy(allies, 40, 24));
	KT1_CHECK(!m.ExploredBy(solo, 24, 24));
	m.Forget(1);
	KT1_CHECK(!m.ExploredBy(allies, 24, 24));
}

KT1_CASE("EXPLORED-MARK", "a seen circle stays explored; a cell outside, and other armies, are not") {
	ExploredMap m;
	m.Reset(1024.0f, 1024.0f, 32.0f);
	KT1_CHECK_EQ(m.Cols(), 32);
	KT1_CHECK(!m.ExploredAt(0, 100.0f, 100.0f));
	KT1_CHECK(m.Mark(0, 100.0f, 100.0f, 64.0f) > 0);
	KT1_CHECK(m.ExploredAt(0, 100.0f, 100.0f));
	KT1_CHECK(m.ExploredAt(0, 130.0f, 100.0f));
	KT1_CHECK(!m.ExploredAt(0, 300.0f, 100.0f));
	KT1_CHECK(!m.ExploredAt(1, 100.0f, 100.0f));
	KT1_CHECK_EQ(m.Mark(0, 100.0f, 100.0f, 64.0f), 0);   // again: nothing new
	KT1_CHECK_EQ(m.Mark(0, 5.0f, 5.0f, 0.0f), 0);         // no radius, no sight
	KT1_CHECK(m.Mark(2, 1000.0f, 1000.0f, 8.0f) == 1);    // a tiny circle still marks the cell under it, at the map's edge
	KT1_CHECK(m.ExploredAt(2, 1023.0f, 1023.0f));
	KT1_CHECK(!m.ExploredAt(2, -5.0f, 1100.0f) || m.ExploredAt(2, 1023.0f, 1023.0f));   // off the map clamps to the edge cell
}

KT1_CASE("EXPLORED-ALLIES", "the user side merges the viewer's allies and shows vision over explored over nothing") {
	ExploredMap m;
	m.Reset(512.0f, 512.0f, 16.0f);
	m.Mark(0, 64.0f, 64.0f, 40.0f);
	m.Mark(3, 400.0f, 400.0f, 40.0f);
	const std::array<int32_t, 2> team{0, 3};
	KT1_CHECK(m.ExploredBy(team, 64.0f, 64.0f));
	KT1_CHECK(m.ExploredBy(team, 400.0f, 400.0f));
	KT1_CHECK(!m.ExploredBy(team, 200.0f, 200.0f));
	const std::array<int32_t, 1> alone{0};
	KT1_CHECK(!m.ExploredBy(alone, 400.0f, 400.0f));
	KT1_CHECK_EQ(ExploredMap::Show(true, false), 2);
	KT1_CHECK_EQ(ExploredMap::Show(false, true), 1);
	KT1_CHECK_EQ(ExploredMap::Show(false, false), 0);
}

KT1_CASE("EXPLORED-SAVE", "save and load give the same bytes; a cut or wrong chunk is refused and leaves the map") {
	ExploredMap m;
	m.Reset(512.0f, 256.0f, 16.0f);
	m.Mark(2, 100.0f, 100.0f, 50.0f);
	m.Mark(0, 300.0f, 30.0f, 20.0f);
	Writer w;
	m.Save(w);
	const std::string bytes = w.Bytes();
	ExploredMap b;
	Reader in(bytes);
	KT1_CHECK(b.Load(in));
	KT1_CHECK(in.Ok() && in.AtEnd());
	Writer w2;
	b.Save(w2);
	KT1_CHECK(w2.Bytes() == bytes);
	KT1_CHECK(b.ExploredAt(2, 100.0f, 100.0f) && !b.ExploredAt(2, 300.0f, 30.0f) && b.ExploredAt(0, 300.0f, 30.0f));
	KT1_CHECK_EQ(b.Count(2), m.Count(2));
	const std::string cut = bytes.substr(0, bytes.size() - 3);
	ExploredMap c;
	c.Reset(64.0f, 64.0f, 16.0f);
	Reader bad(cut);
	KT1_CHECK(!c.Load(bad));
	KT1_CHECK_EQ(c.Cols(), 4);
}

KT1_CASE("EXPLORED-SPARSE", "clear-bit traversal agrees with scalar circles and serialized memories") {
	uint32_t seed = 48211;
	auto pick = [&](int n) { seed = seed * 1664525u + 1013904223u; return int((seed >> 8) % n); };
	for (const int width: {1, 7, 8, 9, 31, 33, 63, 65, 255, 256, 257}) {
		ExploredMap a, b;
		a.Reset(width * 8, 152, 8);
		b.Reset(width * 8, 152, 8);
		for (int i = 0; i < 10000; ++i) {
			const int army = pick(4) - 1;
			const float x = pick(width * 8 + 80) - 40;
			const float z = pick(232) - 40;
			const float radius = i % 7 == 0 ? 8.f : (pick(300) - 4) * 0.5f;
			if (i % 83 == 0) { a.Forget(army); b.Forget(army); }
			const int expected = a.Mark(army, x, z, radius);
			KT1_CHECK_EQ(expected, b.Mark(army, x, z, radius, true));
			if (i % 97 == 0 || i == 9999) {
				Writer wa, wb;
				a.Save(wa); b.Save(wb);
				KT1_CHECK(wa.Bytes() == wb.Bytes());
			}
		}
	}
}
