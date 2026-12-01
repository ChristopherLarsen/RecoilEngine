/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core cases (LUA-FREE S36): the ram look of scripts/pm/ram.lua stepped frame by frame wakes on the frames
// the Lua thread's Sleeps would, makes its piece calls in the Lua's order, and its saved part reads back the same.

#include <cmath>
#include <string>
#include <vector>

#include "Game/KT1/Core/UnitAnim/Ram.h"
#include "Game/KT1/Core/UnitAnim/UnitAnimSave.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using namespace KT1::Core::UnitAnim;

constexpr int FRAME_MS = 33;   // DESIGN: base unit_script.lua at 30 Hz

struct Run {
	RamState s;
	std::vector<RamCall> calls;
	std::vector<int> impacts, lifts;   // frames
	int hotFrames = 0;
	void Frame(int f, bool built = true) {
		calls.clear();
		if (f == 0) Ram::Start(s, f, !built, FRAME_MS, calls); else Ram::Step(s, f, !built, FRAME_MS, calls);
		for (const RamCall& c : calls) if (c.op == RO_IMPACT) impacts.push_back(f);
		if (!lifts.empty() ? lifts.back() != s.tLift : s.phase != RH_IDLE) lifts.push_back(s.tLift);
		hotFrames += s.hot ? 1 : 0;
	}
};

} // namespace

KT1_CASE("ANM-RAM-01", "the ram cycle wakes on the Lua thread's frames: impact 132 frames after the lift, a cycle of 137") {
	Run r;
	for (int f = 0; f < 600; ++f) r.Frame(f);
	KT1_CHECK_EQ(r.lifts.size(), size_t(5));
	KT1_CHECK_EQ(r.lifts[0], 0);
	KT1_CHECK_EQ(r.impacts.size(), size_t(4));
	KT1_CHECK_EQ(r.impacts[0], 132);   // 20 lift steps of 6 frames, 4 strike steps of 3
	KT1_CHECK_EQ(r.impacts[1] - r.impacts[0], 137);   // + the 4-frame flash and the 1-frame hold
	KT1_CHECK_EQ(r.lifts[1], 137);
	KT1_CHECK_EQ(r.s.cycles, 4);
	KT1_CHECK_EQ(r.hotFrames, 4 * 4);   // the flash shows 4 frames a cycle
}

KT1_CASE("ANM-RAM-02", "under construction the thread sleeps 15 frames and only the start calls are made") {
	Run r;
	int calls = 0;
	for (int f = 0; f < 46; ++f) { r.Frame(f, false); calls += (int)r.calls.size(); }
	KT1_CHECK_EQ(calls, 5);   // hide two hot copies, show two glows, seat the ram
	KT1_CHECK_EQ(r.s.wakeAt, 60);   // woke at 15, 30, 45
	KT1_CHECK(r.s.phase == RH_IDLE);
	r.Frame(60);   // finished: the lift starts at that wake
	KT1_CHECK(r.s.phase == RH_LIFT && r.s.tLift == 60);
}

KT1_CASE("ANM-RAM-03", "the piece calls follow the Lua: eased lift, accelerating strike, flash on at the impact") {
	RamState s;
	std::vector<RamCall> c;
	Ram::Start(s, 0, false, FRAME_MS, c);
	KT1_CHECK_EQ(c.size(), size_t(6));
	KT1_CHECK(c[0].op == RO_HIDE && c[0].piece == RP_RING_HOT && c[1].piece == RP_BAND_HOT);
	KT1_CHECK(c[4].op == RO_MOVE_NOW && c[4].dest == 0);
	KT1_CHECK(c[5].op == RO_MOVE && c[5].piece == RP_RAM);
	const float h1 = Ram::LIFT * (1 - std::cos(Ram::PI * 1 / Ram::LIFT_STEPS)) / 2;
	KT1_CHECK_EQ(c[5].dest, h1);
	KT1_CHECK_EQ(c[5].speed, h1 / 0.2f);
	KT1_CHECK(s.tHotOff == 0 && !s.hot);
	for (int f = 1; f <= 120; ++f) { c.clear(); Ram::Step(s, f, false, FRAME_MS, c); }
	KT1_CHECK(s.phase == RH_STRIKE && std::fabs(s.h - Ram::LIFT * (1 - 0.0625f)) < 1e-5f);
	for (int f = 121; f <= 132; ++f) { c.clear(); Ram::Step(s, f, false, FRAME_MS, c); }
	KT1_CHECK(s.phase == RH_HOLD && s.hot && s.tHotOn == 132 && s.tImpact == 132 && s.cycles == 1 && s.h == 0);
	KT1_CHECK(c.size() == 3 && c[0].op == RO_SHOW && c[2].op == RO_IMPACT);
}

KT1_CASE("ANM-RAM-04", "a ram look mid-cycle in the saved part reads back the same; version 1 has none") {
	Saved a;
	a.ids = {};
	RamSaved m;
	m.pieces[RP_RAM] = 7; m.pieces[RP_RING_HOT] = 8;
	std::vector<RamCall> c;
	Ram::Start(m.s, 10, false, FRAME_MS, c);
	for (int f = 11; f < 150; ++f) { c.clear(); Ram::Step(m.s, f, false, FRAME_MS, c); }
	a.ramIds = {3, 9};
	a.rams = {m, RamSaved()};
	KT1::Core::Registry::Writer w;
	Save(a, w);
	const std::string bytes = w.Bytes();
	KT1::Core::Registry::Reader rd(bytes);
	Saved b;
	KT1_CHECK(Load(b, rd, 100, SAVE_VERSION) && rd.AtEnd());
	KT1_CHECK(b.ramIds == a.ramIds && b.rams.size() == 2);
	KT1_CHECK(b.rams[0].pieces[RP_RAM] == 7 && b.rams[0].pieces[RP_BAND_GLOW] == -1);
	KT1_CHECK(b.rams[0].s.wakeAt == m.s.wakeAt && b.rams[0].s.at == m.s.at && b.rams[0].s.h == m.s.h && b.rams[0].s.tImpact == m.s.tImpact);
	KT1::Core::Registry::Writer w2;
	Save(b, w2);
	KT1_CHECK(w2.Bytes() == w.Bytes());
	Saved none;   // version 1: the bytes end after the units
	none.ramIds.clear();
	KT1::Core::Registry::Writer w1;
	Save(none, w1);
	const std::string v1 = w1.Bytes().substr(0, w1.Bytes().size() - 24);   // without the ram, radar, link, stage, function and work counts
	KT1::Core::Registry::Reader r1(v1);
	Saved c1;
	KT1_CHECK(Load(c1, r1, 100, 1) && r1.AtEnd() && c1.ramIds.empty());
}

KT1_CASE("ANM-RAM-IMPACT-RESUME", "a ram saved on its impact frame does not raise it twice and emits the next impact once") {
	Run run;
	for (int f = 0; f <= 132; ++f) run.Frame(f);
	KT1_CHECK(run.impacts == std::vector<int>{132});
	Saved saved;
	saved.ramIds = {7};
	RamSaved ram;
	ram.s = run.s;
	ram.orderedWake = true;
	saved.rams.push_back(ram);
	KT1::Core::Registry::Writer w;
	Save(saved, w);
	const std::string bytes = w.Bytes();
	KT1::Core::Registry::Reader r(bytes);
	Saved restored;
	const bool loaded = Load(restored, r, 100, SAVE_VERSION) && r.AtEnd() && restored.rams.size() == 1;
	KT1_CHECK(loaded);
	if (!loaded) return;
	KT1_CHECK(restored.rams[0].orderedWake);
	const std::string oldBytes = bytes.substr(0, bytes.size() - 1);   // v6 terminated before the ownership trailer
	KT1::Core::Registry::Reader old(oldBytes);
	Saved swept;
	const bool readOld = Load(swept, old, 100, 6) && old.AtEnd() && swept.rams.size() == 1;
	KT1_CHECK(readOld);
	if (readOld) KT1_CHECK(!swept.rams[0].orderedWake && swept.rams[0].s.wakeAt == restored.rams[0].s.wakeAt);
	run.s = restored.rams[0].s;
	run.impacts.clear();
	for (int f = 132; f <= 269; ++f) run.Frame(f);
	run.Frame(269);
	KT1_CHECK(run.impacts == std::vector<int>{269});
	KT1_CHECK_EQ(run.s.cycles, 2);
}
