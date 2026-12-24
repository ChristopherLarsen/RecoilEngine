/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 VisionPoints core cases (port leaves 12-060, 12-061): lifetime, forever, removal and the saved state.

#include <string>
#include <utility>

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

// PARITY:IN8b, units.nx2 XRB3301_script.lua:40-72
KT1_CASE("VPT-SHRINK", "a killed growing viewer's sight loses one map unit a tick for 30 ticks and is then gone") {
	State s;
	s.AddShrinking(5, 100, 200.0f, 30);
	KT1_CHECK(s.RadiusAt(s.points[5], 100, 30) == 199.0f && s.RadiusAt(s.points[5], 102, 30) == 199.0f);
	KT1_CHECK(s.RadiusAt(s.points[5], 103, 30) == 198.0f && s.RadiusAt(s.points[5], 189, 30) == 170.0f);
	KT1_CHECK(s.Expire(189).empty() && s.Expire(190) == std::vector<int32_t>{5});
	KT1_CHECK(ShrunkRadius(10, 24, 30) == 1.0f && ShrunkRadius(10, 89, 30) == 1.0f);   // the smallest circle stays at one
}

KT1_CASE("VPT-SHRINK-SAVE", "a shrinking point goes on after a load; a version 2 save's points keep their radius") {
	State a, b, c;
	a.AddShrinking(5, 100, 200.0f, 30);
	KT1::Core::Registry::Writer w; a.Save(w);
	const std::string bytes = w.Bytes();
	KT1::Core::Registry::Reader r(bytes);
	KT1_CHECK(b.Load(r) && r.AtEnd() && b.RadiusAt(b.points[5], 130, 30) == 189.0f);
	KT1::Core::Registry::Writer old; old.U32(1); old.I32(9); old.I32(60); old.U32(0);   // version 2
	const std::string was = old.Bytes();
	KT1::Core::Registry::Reader o(was);
	KT1_CHECK(c.Load(o, STEADY_SAVE_VERSION) && o.AtEnd() && c.points[9].end == 60 && c.points[9].from == 0);
}

KT1_CASE("VPT-LEFT-SAVE", "the sight of a unit that died after the step is still made after a load; a version 3 save has none waiting") {
	State a, b, c;
	a.Add(9, 0, 0.0f, 30);
	a.deaths = {{1, 100, 200, 30, 5}};
	a.shrinks = {{0, 12.5f, 40, 22, 0}, {2, 7, 8, 9, 0}};
	KT1::Core::Registry::Writer w; a.Save(w);
	const std::string bytes = w.Bytes();
	KT1::Core::Registry::Reader r(bytes);
	b.deaths = {{4, 1, 1, 1, 1}};   // nothing of its own stays
	KT1_CHECK(b.Load(r) && r.AtEnd() && b.deaths.size() == 1 && b.shrinks.size() == 2);
	KT1_CHECK(b.deaths[0].team == 1 && b.deaths[0].x == 100 && b.deaths[0].z == 200 && b.deaths[0].r == 30 && b.deaths[0].s == 5);
	KT1_CHECK(b.shrinks[0].team == 0 && b.shrinks[0].x == 12.5f && b.shrinks[0].r == 22 && b.shrinks[1].team == 2 && b.shrinks[1].z == 8);
	KT1::Core::Registry::Writer again; b.Save(again);
	KT1_CHECK(again.Bytes() == bytes);
	for (size_t n = 0; n < bytes.size(); ++n) {
		const std::string part = bytes.substr(0, n);
		KT1::Core::Registry::Reader cut(part);
		State d;
		KT1_CHECK(!d.Load(cut));
	}
	const std::string was = bytes.substr(0, 8 + 12);   // version 3 ends after the viewers
	KT1::Core::Registry::Reader old(was);
	c.shrinks = a.shrinks;
	KT1_CHECK(c.Load(old, LEFT_SAVE_VERSION - 1) && old.AtEnd() && c.points.count(9) == 1 && c.deaths.empty() && c.shrinks.empty());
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
	v.Complete(70, {15, 300});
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
	KT1_CHECK(bytes.size() == 16 + 2 * 12 + VIEWER_BYTES);
	const std::string part = bytes.substr(0, bytes.size() - 2);
	KT1::Core::Registry::Reader cut(part);
	State c;
	KT1_CHECK(!c.Load(cut));
}

// PARITY:IN8a, lua.nx2 lua/RemoteViewing.lua:76-201 and lua/sim/Unit.lua:491-548. 30 steps: a charge of 1 s; 15: a look at
// the paid share each 0.5 s; 300: 10 s to come back (units.nx2 XAB3301_unit.bp:105).
namespace {
constexpr Times RV{15, 300};
void Pay(Viewer& v, int32_t f) { v.Complete(f, RV); }
} // namespace

KT1_CASE("VPT-RV-IDLE", "a finished viewer that was told nothing asks for nothing and shows nothing") {
	Viewer v;
	for (int32_t f = 0; f < 900; ++f) v.Step(f, true, true, 1, RV);
	KT1_CHECK(!v.drain && !v.show && !v.charging);
}

KT1_CASE("VPT-RV-CHARGE", "every place costs a whole charge; during a charge an order only changes the place") {
	Viewer v;
	v.Order(10, 20);
	v.Price(30);
	for (int i = 0; i < 29; ++i) { v.Ask(30); KT1_CHECK(v.Grant(i, 1, 30, RV) && v.charging); }
	const int32_t paid = v.paid;
	v.Order(30, 40);
	v.Price(99);                                      // the price of the start stands
	KT1_CHECK(!v.show && v.paid == paid && v.cost == 30);
	v.Ask(30);
	KT1_CHECK(v.Grant(29, 1, 30, RV) && !v.Grant(30, 1, 30, RV));   // the charge is paid: nothing more waits
	KT1_CHECK(v.show && v.drain && v.vx == 30 && v.vz == 40 && !v.charging);
	v.Order(50, 60);                                  // the second place: the first stays in view until it is paid
	KT1_CHECK(v.charging && v.paid == 0 && v.show && v.vx == 30);
	Pay(v, 100);
	KT1_CHECK(v.show && v.vx == 50 && v.vz == 60);
}

KT1_CASE("VPT-RV-CHARGE-TICKS", "the charge is 10 ticks of cost / 10 at 30 steps and at 10: a second at full supply, 13 settles a tick at 75 %, 25 at 50 %, never at none, and all of it drawn") {
	for (const int32_t fps : {30, 10}) {
		// full supply: one tick each tenth of a second
		for (const auto& [share, settles] : {std::pair{1.0f, 10}, std::pair{0.75f, 130}, std::pair{0.5f, 250}}) {
			Viewer v;
			v.Order(1, 2);
			v.Price(40);
			float drawn = 0;
			int32_t n = 0;
			while (v.charging && n < 1000) {   // a settle: a tenth of a second of asks, each answered on its own
				int asks = 0;
				for (int k = 0; k < fps / 10; ++k) {
					const float want = v.Ask(static_cast<float>(fps));
					if (want > 0) { drawn += want * share; ++asks; }
				}
				for (int k = 0; k < asks; ++k) KT1_CHECK(v.Grant(n, share, static_cast<float>(fps), RV));
				++n;
			}
			KT1_CHECK(n == settles && drawn > 39.99f && drawn < 40.01f);
		}
		Viewer dry;
		dry.Order(1, 2);
		dry.Price(40);
		for (int32_t n = 0; n < 1000; ++n) { dry.Ask(static_cast<float>(fps)); dry.Grant(n, 0, static_cast<float>(fps), RV); }
		KT1_CHECK(dry.charging && dry.paid == 0 && dry.rest == 4);
	}
}

KT1_CASE("VPT-RV-FREE", "a charge that costs nothing takes its second all the same, at 30 steps and at 10") {
	for (const int32_t fps : {30, 10}) {
		Viewer v;
		v.Order(1, 2);
		for (int32_t n = 0; n < fps - 1; ++n) v.Free(n, static_cast<float>(fps), RV);
		KT1_CHECK(v.charging);
		v.Free(fps - 1, static_cast<float>(fps), RV);
		KT1_CHECK(!v.charging && v.placed);
	}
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

KT1_CASE("VPT-RV-STEPS-SAVE", "a charge saved in steps starts over in ticks") {
	State a;
	a.viewers[40].Order(10, 20);
	KT1::Core::Registry::Writer w;
	a.Save(w);
	std::string bytes = w.Bytes();
	// a version 4 record is the same without the last three numbers of its one viewer; the two empty lists follow
	bytes.erase(bytes.size() - 8 - 12, 12);
	KT1::Core::Registry::Reader r(bytes);
	State b;
	KT1_CHECK(b.Load(r, TICK_SAVE_VERSION - 1) && r.AtEnd());
	KT1_CHECK(b.viewers[40].charging && b.viewers[40].paid == 0 && b.viewers[40].cost == 0 && b.viewers[40].x == 10);
}

KT1_CASE("VPT-CIVILIANS", "MR1: a civilian unit is seen from half its sight for ten seconds, a blind one from five map units") {
	KT1_CHECK(RevealRadius(26) == 13 && RevealRadius(0) == 5 && RevealRadius(-1) == 5);
	State s;
	s.Add(4, 30, REVEAL_S, 30);
	KT1_CHECK(s.Expire(329).empty() && s.Expire(330) == std::vector<int32_t>{4});
}
