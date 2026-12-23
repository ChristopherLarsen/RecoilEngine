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

KT1_CASE("VPT-DEATH-SIGHT", "PARITY:IN8c only a finished aircraft shot down in the air leaves its sight") {
	KT1_CHECK(LeavesSight(false, false, false, true));
	KT1_CHECK(!LeavesSight(true, false, false, true) && !LeavesSight(false, true, false, true));
	KT1_CHECK(!LeavesSight(false, false, true, true) && !LeavesSight(false, false, false, false));
}

KT1_CASE("VPT-REUSE", "an externally removed marker cannot move or remove a new point using the same id") {
	State s;
	s.Add(9, 10, 0.0f, 30);
	s.viewers[40].point = 9;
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
	Viewer& v = a.viewers[40];
	v.Order(12.5f, 30);
	v.Paid(70, {1, 15, 300});
	v.Order(99, 98);
	v.paid = 3; v.point = 9; v.px = 12.5f; v.pz = 30; v.drawn = true; v.retryAt = 77;
	KT1::Core::Registry::Writer w; a.Save(w);
	const std::string bytes = w.Bytes();
	State b;
	KT1::Core::Registry::Reader r(bytes);
	KT1_CHECK(b.Load(r) && r.AtEnd());
	KT1_CHECK(b.points[5].end == 60 && b.points[9].end == FOREVER);
	const Viewer& got = b.viewers[40];
	KT1_CHECK(got.charging && got.paid == 3 && got.x == 99 && got.placed && got.vx == 12.5f && got.show && got.drain);
	KT1_CHECK(got.checkAt == 85 && got.retryAt == 77 && got.point == 9 && got.pz == 30 && got.drawn);
	KT1::Core::Registry::Writer again; b.Save(again);
	KT1_CHECK(again.Bytes() == bytes);
	KT1_CHECK(bytes.size() == 8 + 2 * 8 + VIEWER_BYTES);
	const std::string part = bytes.substr(0, bytes.size() - 2);
	KT1::Core::Registry::Reader cut(part);
	State c;
	KT1_CHECK(!c.Load(cut));
}

// PARITY:IN8a, lua.nx2 lua/RemoteViewing.lua:76-201 and lua/sim/Unit.lua:491-548. 30 steps: a charge of 1 s; 15: a look at
// the paid share each 0.5 s; 300: 10 s to come back (units.nx2 XAB3301_unit.bp:105).
namespace {
constexpr Times RV{30, 15, 300};
void Pay(Viewer& v, int32_t f) { for (int i = 0; i < RV.charge; ++i) v.Paid(f + i, RV); }
} // namespace

KT1_CASE("VPT-RV-IDLE", "a finished viewer that was told nothing asks for nothing and shows nothing") {
	Viewer v;
	for (int32_t f = 0; f < 900; ++f) v.Step(f, true, true, 1, RV);
	KT1_CHECK(!v.drain && !v.show && !v.charging);
}

KT1_CASE("VPT-RV-CHARGE", "every place costs a whole charge; during a charge an order only changes the place") {
	Viewer v;
	v.Order(10, 20);
	for (int i = 0; i < 29; ++i) KT1_CHECK(!v.Paid(i, RV));
	v.Order(30, 40);
	KT1_CHECK(!v.show && v.Paid(29, RV));
	KT1_CHECK(v.show && v.drain && v.vx == 30 && v.vz == 40 && !v.charging);
	v.Order(50, 60);                                  // the second place: the first stays in view until it is paid
	KT1_CHECK(v.charging && v.paid == 0 && v.show && v.vx == 30);
	Pay(v, 100);
	KT1_CHECK(v.show && v.vx == 50 && v.vz == 60);
}

KT1_CASE("VPT-RV-SHORT", "anything below its whole upkeep takes the view away within half a second; it tries again after 10 s, still asking") {
	Viewer v;
	v.Order(10, 20);
	Pay(v, 0);                                        // up at step 29
	for (int32_t f = 30; f < 100; ++f) v.Step(f, true, true, 1, RV);
	KT1_CHECK(v.show);
	int32_t gone = -1;
	for (int32_t f = 100; f < 200 && gone < 0; ++f) { v.Step(f, true, true, 0.5f, RV); if (!v.show) gone = f; }
	KT1_CHECK(gone >= 100 && gone < 115 && v.drain);
	for (int32_t f = gone + 1; f < gone + 300; ++f) v.Step(f, true, true, 1, RV);
	KT1_CHECK(!v.show);
	v.Step(gone + 300, true, true, 1, RV);
	KT1_CHECK(v.show && v.vx == 10);
}

KT1_CASE("VPT-RV-SWITCH", "switched off: no upkeep and no view at once; on: upkeep at once, the view after 10 s; an idle one pays those 10 s") {
	Viewer v;
	v.Order(10, 20);
	Pay(v, 0);
	v.Step(30, false, true, 1, RV);
	KT1_CHECK(!v.show && !v.drain);
	v.Step(60, true, true, 1, RV);
	KT1_CHECK(!v.show && v.drain);
	v.Step(359, true, true, 1, RV);
	KT1_CHECK(!v.show);
	v.Step(360, true, true, 1, RV);
	KT1_CHECK(v.show && v.drain);
	Viewer idle;
	idle.Step(0, false, true, 1, RV);
	idle.Step(1, true, true, 1, RV);
	KT1_CHECK(idle.drain);
	idle.Step(301, true, true, 1, RV);
	KT1_CHECK(!idle.drain && !idle.show);
}

KT1_CASE("VPT-RV-EMPTY", "an empty store takes the view; a charge paid meanwhile shows its place only when the sensors are back") {
	Viewer v;
	v.Order(10, 20);
	Pay(v, 0);
	v.Step(30, true, false, 1, RV);
	KT1_CHECK(!v.show && v.drain);
	v.Order(50, 60);
	Pay(v, 40);
	KT1_CHECK(!v.show && v.vx == 50);
	v.Step(100, true, true, 1, RV);
	v.Step(399, true, true, 1, RV);
	KT1_CHECK(!v.show);
	v.Step(400, true, true, 1, RV);
	KT1_CHECK(v.show && v.vx == 50);
}

KT1_CASE("VPT-RV-GIVEN", "a viewer that changed hands starts anew, and what stood for the old owner is still known") {
	Viewer v;
	v.Order(10, 20);
	Pay(v, 0);
	v.point = 7; v.drawn = true;
	const Viewer n = Handed(v);
	KT1_CHECK(!n.show && !n.drain && !n.placed && n.point == 7 && n.drawn);
}

KT1_CASE("VPT-RV-OLD-SAVE", "a version 1 save gives its points; its viewers start anew") {
	KT1::Core::Registry::Writer w;
	w.U32(1); w.I32(9); w.I32(FOREVER);
	w.U32(1); w.I32(40); w.U8(2); w.F32(1); w.F32(2); w.I32(9); w.I32(77);
	const std::string bytes = w.Bytes();
	KT1::Core::Registry::Reader r(bytes);
	State s;
	KT1_CHECK(s.Load(r, OLD_SAVE_VERSION) && r.AtEnd() && s.points.count(9) == 1 && s.viewers.empty());
}
