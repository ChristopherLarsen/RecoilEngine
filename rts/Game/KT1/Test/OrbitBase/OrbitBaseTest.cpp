/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OrbitBase core cases (port leaf 12-065): one child, re-queue after its death, the base's death, saved state.

#include <string>

#include "Game/KT1/Core/OrbitBase/OrbitBase.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::OrbitBase;

KT1_CASE("ORB-ONE", "a base's first child is free (XEB2402_Script.lua:12-15, 51-60); with it living it orders none; after its death it orders one when idle") {
	State s;
	KT1_CHECK(s.First(10));
	s.Adopt(10, 20);
	KT1_CHECK(!s.First(10));
	KT1_CHECK(!s.Wants(10, true, true));
	KT1_CHECK(!s.Wants(10, false, false));
	KT1_CHECK(s.Of(10) == NONE);
	KT1_CHECK(s.Wants(10, false, true));
	KT1_CHECK(!s.First(10));                    // only the first is free
	s.Gone(10);
	KT1_CHECK(s.First(10));                     // a new base of that id
}

KT1_CASE("ORB-GONE", "the base's end hands back its child once") {
	State s;
	s.Adopt(10, 20);
	KT1_CHECK(s.Gone(10) == 20 && s.Gone(10) == NONE);
}

KT1_CASE("ORB-SAVE", "the saved pairs come back and write the same bytes; a cut chunk is refused") {
	State a;
	a.Adopt(10, 20); a.Adopt(11, NONE);
	KT1::Core::Registry::Writer w; a.Save(w);
	const std::string bytes = w.Bytes();
	State b;
	KT1::Core::Registry::Reader r(bytes);
	KT1_CHECK(b.Load(r) && r.AtEnd() && b.Of(10) == 20 && !b.First(11));   // a base that lost its child gets no free one from a load
	const std::string part = bytes.substr(0, bytes.size() - 1);
	KT1::Core::Registry::Reader cut(part);
	State c;
	KT1_CHECK(!c.Load(cut));
}

KT1_CASE("ORB-SAVE-WAITING", "the child of a base that died or changed hands after the step still follows it after a load; a version 1 save has none waiting") {
	State a;
	a.Adopt(10, 20);
	a.doomed = {21, 22};
	a.handed = {{23, 3}, {24, 4}};
	KT1::Core::Registry::Writer w; a.Save(w);
	const std::string bytes = w.Bytes();
	State b;
	KT1::Core::Registry::Reader r(bytes);
	KT1_CHECK(b.Load(r) && r.AtEnd() && b.Of(10) == 20 && b.doomed == a.doomed && b.handed == a.handed);
	b.Removed(22); b.Removed(23); b.Removed(20);   // the units themselves go before the step
	KT1_CHECK(b.doomed == std::vector<int32_t>{21} && b.handed.size() == 1 && b.handed[0].first == 24 && b.Of(10) == NONE);
	for (size_t n = 0; n < bytes.size(); ++n) {
		const std::string part = bytes.substr(0, n);
		KT1::Core::Registry::Reader cut(part);
		State c;
		KT1_CHECK(!c.Load(cut));
	}
	KT1::Core::Registry::Writer old; old.U32(1); old.I32(10); old.I32(20);
	const std::string was = old.Bytes();
	KT1::Core::Registry::Reader o(was);
	KT1_CHECK(b.Load(o, PAIRS_SAVE_VERSION) && o.AtEnd() && b.Of(10) == 20 && b.doomed.empty() && b.handed.empty());
	KT1::Core::Registry::Reader later(bytes);
	KT1_CHECK(!b.Load(later, SAVE_VERSION + 1));
}

KT1_CASE("ORB-MANUAL", "a satellite ordered by hand is refused while one lives or is already ordered") {
	State s;
	KT1_CHECK(s.RefusesManual(10, false, 0, true)); // one click must not queue a batch
	KT1_CHECK(!s.RefusesManual(10, false, 0));   // none, none ordered: allowed
	KT1_CHECK(s.RefusesManual(10, true, 0));     // a living satellite
	KT1_CHECK(s.RefusesManual(10, false, 1));    // one queued or in the build
	s.Adopt(10, 20);
	KT1_CHECK(s.RefusesManual(10, false, 0));    // linked child still recorded
	s.Adopt(11, 21);
	s.Unlink(20);
	KT1_CHECK(s.Of(10) == NONE && s.Of(11) == 21);
	KT1_CHECK(s.Wants(10, false, true));
	KT1_CHECK(s.Gone(10) == NONE);
	KT1_CHECK(!s.RefusesManual(10, false, 0));
}

KT1_CASE("ORB-CANCEL", "a finished satellite lost is ordered again once; one lost in the build is not (XEA0002_script.lua:24-28, 46-51)") {
	State s;
	s.Adopt(10, 20);
	s.Unlink(20);
	KT1_CHECK(s.Wants(10, false, true));
	KT1_CHECK(!s.Wants(10, false, true));        // the player took the order away
	s.Adopt(10, 21, true);
	KT1_CHECK(s.RefusesManual(10, true, 1));
	s.Unlink(21);                                // cancelled in the build
	KT1_CHECK(!s.Wants(10, false, true) && !s.RefusesManual(10, false, 0));
	s.Adopt(10, 22, true);                       // ordered by hand, and finished
	KT1_CHECK(s.Finished(10, 100, 150) && !s.Finished(10, 101, 150));
	s.Adopt(10, 22);
	KT1_CHECK(!s.Leaves(10, 249) && s.Leaves(10, 250) && !s.Leaves(10, 251));
	KT1_CHECK(!s.Wants(10, false, false) && s.Wants(10, false, true));
}

KT1_CASE("ORB-OPENS", "the first satellite is there when the arms are open, and none is taken by hand meanwhile (XEB2402_Script.lua:33-62, 106-118)") {
	State s;
	KT1_CHECK(!s.Opened(10, 1000, 100) && s.First(10) && s.RefusesManual(10, false, 0));
	KT1_CHECK(!s.Opened(10, 1099, 100) && s.Opened(10, 1100, 100));
	s.held[11] = 7; s.owed.insert(12); s.making.insert(13); s.child[13] = 5;
	KT1::Core::Registry::Writer w; s.Save(w);
	const std::string bytes = w.Bytes();
	KT1::Core::Registry::Reader r(bytes);
	State b;
	KT1_CHECK(b.Load(r) && r.AtEnd() && b.opens == s.opens && b.held == s.held && b.owed == s.owed && b.making == s.making);
	s.Adopt(10, 20);
	KT1_CHECK(!s.First(10) && s.opens.empty());
}

KT1_CASE("ORB-WAY", "the hatch opens for a satellite in the making; the arm goes aside once it is there, and both come back after it has left") {
	using KT1::Core::OrbitBase::Way;
	State s;
	KT1_CHECK(s.WayOf(10, false) == Way::SHUT);
	s.Opened(10, 1000, 100);
	KT1_CHECK(s.WayOf(10, false) == Way::OPEN);
	s.Adopt(10, 20);
	s.held[10] = 1150;
	KT1_CHECK(s.WayOf(10, false) == Way::CLEAR && s.Leaves(10, 1150));
	KT1_CHECK(s.WayOf(10, true) == Way::CLEAR && s.WayOf(10, false) == Way::SHUT);
	s.Unlink(20);
	s.Adopt(10, 21, true);
	KT1_CHECK(s.WayOf(10, true) == Way::OPEN);
	KT1_CHECK(s.Finished(10, 2000, 150) && s.WayOf(10, true) == Way::CLEAR);
}
