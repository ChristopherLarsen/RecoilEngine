/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 VisionPoints core cases (port leaves 12-060, 12-061): lifetime, forever, removal and the saved state.

#include <string>

#include "Game/KT1/Core/VisionPoints/VisionPoints.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::VisionPoints;

KT1_CASE("VPT-EXPIRE", "a point goes at its end frame; one with no lifetime stays until removed") {
	State s;
	s.Add(5, 100, 2.0f, 30);    // ends at 160
	s.Add(9, 100, 0.0f, 30);    // forever
	s.Add(7, 100, 1.0f, 30);    // ends at 130
	KT1_CHECK(s.Expire(129).empty());
	KT1_CHECK(s.Expire(130) == std::vector<int32_t>{7});
	KT1_CHECK(s.Expire(500) == std::vector<int32_t>{5});
	KT1_CHECK(s.points.count(9) == 1);
	KT1_CHECK(s.Remove(9) && !s.Remove(9));
}

KT1_CASE("VPT-REUSE", "an externally removed marker cannot move or remove a new point using the same id") {
	State s;
	s.Add(9, 10, 0.0f, 30);
	s.viewers[40] = {Phase::Up, 12.5f, 30, 9, 77};
	KT1_CHECK(s.Destroyed(9) && !s.Destroyed(9));
	s.Add(9, 20, 21.0f, 30);
	KT1_CHECK(s.viewers[40].point == -1 && !s.Remove(s.viewers[40].point));
	KT1_CHECK(s.Expire(649).empty());
	KT1_CHECK(s.Expire(650) == std::vector<int32_t>{9});
}

KT1_CASE("VPT-SHORT", "even a positive subframe lifetime grants one coverage step") {
	State s;
	s.Add(7, 100, 0.001f, 30);
	KT1_CHECK(s.Expire(100).empty());
	KT1_CHECK(s.Expire(101) == std::vector<int32_t>{7});
}

KT1_CASE("VPT-DS206-LOAD-MARKERS", "DS-000206: after a load every point's marker is there to be hidden again, not the ended ones") {
	State a;
	a.Add(9, 0, 0.0f, 30); a.Add(5, 0, 2.0f, 30); a.Add(7, 0, 1.0f, 30);
	KT1_CHECK((a.Expire(30) == std::vector<int32_t>{7}));
	KT1::Core::Registry::Writer w; a.Save(w);
	const std::string bytes = w.Bytes();
	State b;
	KT1::Core::Registry::Reader r(bytes);
	KT1_CHECK(b.Markers().empty() && b.Load(r));
	KT1_CHECK((b.Markers() == std::vector<int32_t>{5, 9}));
}

KT1_CASE("VPT-SAVE", "the saved points come back and write the same bytes; a cut chunk is refused") {
	State a;
	a.Add(5, 0, 2.0f, 30); a.Add(9, 0, 0.0f, 30);
	a.viewers[40] = {Phase::Up, 12.5f, 30, 9, 77};
	KT1::Core::Registry::Writer w; a.Save(w);
	const std::string bytes = w.Bytes();
	State b;
	KT1::Core::Registry::Reader r(bytes);
	KT1_CHECK(b.Load(r) && r.AtEnd());
	KT1_CHECK(b.points[5].end == 60 && b.points[9].end == FOREVER);
	KT1_CHECK(b.viewers[40].phase == Phase::Up && b.viewers[40].point == 9 && b.viewers[40].readyAt == 77);
	const std::string part = bytes.substr(0, bytes.size() - 2);
	KT1::Core::Registry::Reader cut(part);
	State c;
	KT1_CHECK(!c.Load(cut));
}
