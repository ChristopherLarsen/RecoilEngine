/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Intel/IntelFactsState.h, engine-free (LUA-FREE H06 part 2): rule IntelFacts' state (Init's cfg and per-def tables, units,
// sources with their stamps, shot records and circles, slots and rows) saved and loaded into a fresh one writes the same bytes
// and goes on as the unbroken one; a cut chunk, or sizes and slots the rule never makes, are refused and change nothing.

#pragma GCC optimize("fp-contract=off")

#include "../KT1Test.h"

#include <string>

#include "Game/KT1/Core/Intel/IntelFactsState.h"

using namespace KT1::IntelFactsCore;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

KT1_CASE("INTEL-EMITTING", "12-053: dormant, zero-range and transferred sensors cannot emit a pulse") {
	Sens s;
	s.has = s.hasDr = true;
	s.dr = 30.0f;
	s.pc.a = 1;
	KT1_CHECK(!s.Emitting(1));
	s.pc.placed = true;
	KT1_CHECK(s.Emitting(1) && !s.Emitting(2));
	s.hasDr = false;
	KT1_CHECK(!s.Emitting(1));
	s.hasDr = true;
	s.dr = 0;
	KT1_CHECK(!s.Emitting(1));
}

namespace {
	constexpr int UNITS = 50;        // the unit limit of these cases
	constexpr float CELL = 3.0f;     // the vision cell (SF-010b's)

	std::string Saved(const State& s) {
		Writer w;
		SaveState(s, w);
		return w.Bytes();
	}

	// what Init sets (the geometry and times of IntelFactsTest's SF-010b, sensors on, per-def tables)
	Cfg Init() {
		Cfg c;
		Geometry& g = c.rules.geo;
		g.fe = CELL; g.ce = 2 * CELL; g.fnx = 100; g.fnz = 100; g.cnx = 50; g.cnz = 50; g.MU = 1;
		c.rules.cell = CELL;
		c.rules.redrawFraction = 0.25f;
		c.rules.landedHeight = 2.5f;
		c.rules.landedVision = 0.5f;
		Seconds sec;
		sec.redrawInterval = 0.8f;
		sec.moveLagEnter = 0.4f;
		sec.moveLagLeave = 1.2f;
		c.rules.steps = Steps::From(sec, 30, true, 12);
		c.sensors = 1;
		c.waterSeesSub = true;
		c.ok = true;
		for (int k = 0; k < NSENS; ++k) c.sensCell[k] = 8.0f * static_cast<float>(k + 1);
		c.air = {0, 1, 0};
		c.lua = {0, 0, 1};
		c.onoff = {1};
		c.full = {0, 0, 0, 1};
		return c;
	}

	// unit u's source moving east: its vision and radar stamp and shot record through the Core, as Run does
	void Move(State& s, int u, float f) {
		Src& src = s.srcs[u];
		const float x = 10.0f + f * 1.5f, z = 20.0f;
		float qx, qz, sx, sz;
		Stamp(s.cfg.rules, src.st, x, z, src.vr * s.cfg.rules.geo.MU, f, CELL, qx, qz);
		Shot(s.cfg.rules.steps, src.sh, qx, qz, CELL, f, sx, sz);
		Sens& radar = src.sens[0];
		Stamp(s.cfg.rules, radar.st, x, z, radar.r * s.cfg.rules.geo.MU, f, s.cfg.sensCell[0], qx, qz);
		Shot(s.cfg.rules.steps, radar.sh, qx, qz, s.cfg.sensCell[0], f, sx, sz);
		radar.pc.x = sx; radar.pc.z = sz; radar.pc.mark = static_cast<int>(f);
		src.mark = static_cast<int>(f);
		Cells(s.cfg.rules.geo, x, z, s.slots[2].row);
	}

	State Busy() {
		State s;
		s.cfg = Init();
		s.units.assign(UNITS, Unit{});
		s.srcs.assign(UNITS, Src{});
		s.waits.assign(UNITS, {});
		s.slots.resize(4);
		Src& src = s.srcs[7];
		src.present = true; src.hasV = true; src.vr = 21.0f; src.hasW = true; src.wr = 9.0f; src.anySens = true;
		src.slotA = 1; src.landed = 0; src.under = 1; src.upOff = true; src.scale = 0.75f;
		s.waits[7] = {32, 5, 5, 90};                            // its jammer off, sensors and stealth in a wait until 90
		s.waits[12] = {2, 4, 4, -1};                            // a wait that was stopped
		src.sens[0].has = true; src.sens[0].r = 30.0f; src.sens[0].hasDr = true; src.sens[0].dr = 30.0f;
		src.sens[0].pc = Placed{1, 0, 0.0f, 0.0f, 144.0f, 9.0f, true};
		src.sens[0].trail = true; src.sens[0].tlx = 4.5f; src.sens[0].tlz = 19.5f;
		s.units[7].built = true; s.units[7].slot = 2;
		s.slots[2].u = 7; s.slots[2].readU = 7; s.slots[2].hasRow = true;
		s.slots[2].row.def = 1; s.slots[2].row.own = 1; s.slots[2].row.landed = true;
		s.slots[3].u = 12;                                   // put there, not read yet
		s.units[12].slot = 3; s.units[12].fresh = true;
		s.freshIds = {12};
		s.lastShadow = true;
		for (int f = 0; f < 60; f += 4) Move(s, 7, static_cast<float>(f));
		return s;
	}

	// a fresh rule after Start: every unit new, no slot
	State Started() {
		State s;
		s.units.assign(UNITS, Unit{});
		s.srcs.assign(UNITS, Src{});
		s.waits.assign(UNITS, {});
		return s;
	}
}

KT1_CASE("INTF-OWNER", "initial cloak follows each team controller in a mixed human and AI alliance") {
	Cfg c;
	c.human = {1, 0};
	KT1_CHECK(c.HumanOwner(2, 0) && !c.HumanOwner(1, 1));
	c.humanTeam = {1, 0, 1};
	KT1_CHECK(c.HumanOwner(0, 0) && !c.HumanOwner(1, 0));
	KT1_CHECK(c.HumanOwner(2, 1) && !c.HumanOwner(-1, 0) && !c.HumanOwner(3, 0));
}

KT1_CASE("INTF-SAVE", "save, load into a fresh state: the same bytes and values, and it goes on as the unbroken state") {
	State s = Busy();
	const std::string first = Saved(s);
	State loaded = Started();
	Reader in(first);
	KT1_CHECK(LoadState(loaded, in));
	KT1_CHECK(in.Ok() && in.AtEnd());
	KT1_CHECK(Saved(loaded) == first);
	// Init's cfg is there without a second Init (int_coverage does not call it after a load)
	KT1_CHECK(loaded.cfg.ok);
	KT1_CHECK_EQ(loaded.cfg.rules.steps.lagL, s.cfg.rules.steps.lagL);
	KT1_CHECK_EQ(loaded.cfg.rules.landedVision, 0.5f);
	KT1_CHECK_EQ(loaded.cfg.air.size(), size_t(3));
	KT1_CHECK_EQ(int(loaded.cfg.full[3]), 1);
	KT1_CHECK_EQ(loaded.cfg.sensCell[3], 32.0f);
	const Src& src = loaded.srcs[7];
	KT1_CHECK(src.present && src.upOff);
	ShoreSonar back = src.shore, unbroken = s.srcs[7].shore;   // IN3: it was shut ashore, so it waits a second in the water
	KT1_CHECK(back.wet == 1 && back.shut && back.until == 90);
	KT1_CHECK(!back.Hears(true, 89, 30) && !unbroken.Hears(true, 89, 30) && !back.Hears(true, 118, 30) && !unbroken.Hears(true, 118, 30));
	KT1_CHECK(back.Hears(true, 119, 30) && unbroken.Hears(true, 119, 30));
	KT1_CHECK_EQ(src.st.stamps, s.srcs[7].st.stamps);
	KT1_CHECK_EQ(src.sh.hf.size(), s.srcs[7].sh.hf.size());
	KT1_CHECK_EQ(src.sens[0].pc.r2, 144.0f);
	KT1_CHECK_EQ(loaded.units[12].slot, 3);
	KT1_CHECK_EQ(loaded.freshIds.size(), size_t(1));
	KT1_CHECK(loaded.slots[2].hasRow && loaded.slots[2].row.landed);
	KT1_CHECK(loaded.lastShadow);
	// on: both move on the same way
	for (int f = 60; f < 100; f += 4) {
		Move(s, 7, static_cast<float>(f));
		Move(loaded, 7, static_cast<float>(f));
	}
	KT1_CHECK(Saved(loaded) == Saved(s));
}

KT1_CASE("INTF-SAVE-REFUSE", "a cut chunk, sources and units of different lengths or a slot out of range are refused; nothing changes") {
	const std::string bytes = Saved(Busy());
	State other = Started();
	other.lastShadow = true;
	const std::string before = Saved(other);
	for (const size_t keep : {bytes.size() - 1, bytes.size() / 2, size_t(5)}) {
		const std::string cut = bytes.substr(0, keep);
		Reader bad(cut);
		KT1_CHECK(!LoadState(other, bad));
		KT1_CHECK(Saved(other) == before);
	}
	State shortSrcs = Busy();
	shortSrcs.srcs.resize(UNITS - 1);
	const std::string b1 = Saved(shortSrcs);
	Reader r1(b1);
	KT1_CHECK(!LoadState(other, r1));
	State farSlot = Busy();
	farSlot.units[20].slot = 9;
	const std::string b2 = Saved(farSlot);
	Reader r2(b2);
	KT1_CHECK(!LoadState(other, r2));
	KT1_CHECK(Saved(other) == before);
}

KT1_CASE("INTF-SAVE-WAIT", "IN5: a unit's one wait comes back and ends when it would have; a stopped one stays stopped") {
	using KT1::Core::Intel::Kind;
	State s = Busy(), loaded = Started();
	const std::string bytes = Saved(s);
	Reader in(bytes);
	KT1_CHECK(LoadState(loaded, in) && in.AtEnd());
	for (State* one : {&s, &loaded}) {
		auto& u = one->waits[7];
		KT1_CHECK(!u.Step(Kind::Sensors, true, true, 89, 60) && u.Step(Kind::Sensors, true, true, 90, 60) && u.Step(Kind::Stealth, true, true, 90, 60));
		KT1_CHECK(!u.Step(Kind::Jammer, true, false, 90, 60) && !u.Step(Kind::Jammer, true, true, 100, 60) && u.Step(Kind::Jammer, true, true, 160, 60));
		auto& stopped = one->waits[12];
		KT1_CHECK(!stopped.Step(Kind::Stealth, true, true, 9000, 60) && !stopped.Step(Kind::ShoreSonar, true, true, 9000, 60));
		KT1_CHECK(stopped.Step(Kind::Stealth, true, true, 9060, 60));
	}
	KT1_CHECK(Saved(loaded) == Saved(s));
	State bad = Busy();
	bad.waits[7].off = 1;                                    // off and waiting at once: the rule never makes it
	const std::string broken = Saved(bad);
	Reader r(broken);
	KT1_CHECK(!LoadState(loaded, r));
}

KT1_CASE("INTF-SAVE-V3", "IN5: a v3 save, with two waits in each source, loads with none running") {
	State old = Started();
	old.srcs[7].present = true;
	old.srcs[7].grow = 0.5f;
	const std::string now = Saved(old);
	// v3 had the switch's wait (8 bytes) before each of the two grow shares, the shore wait (9) at the record's end, and no list of waits (8)
	const std::string plain = Saved(Started());
	KT1_CHECK(now.size() > plain.size());
	const size_t record = now.size() - plain.size(), tail = 4 + 4 + 1;           // the list of slots (two counts) and lastShadow
	const size_t end = now.size() - tail - 8, last = end - 5;                    // the second grow share and its flag
	size_t first = 0;
	const std::string share = now.substr(last, 5);
	first = now.find(share, end - record);
	KT1_CHECK(first != std::string::npos && first < last);
	const std::string v3 = now.substr(0, first) + std::string(8, 1) + now.substr(first, last - first) + std::string(8, 1) + share + std::string(9, 1) + now.substr(end + 8);
	Reader r(v3);
	State loaded = Started();
	KT1_CHECK(LoadState(loaded, r, 3) && r.AtEnd());
	KT1_CHECK(loaded.srcs[7].present && loaded.srcs[7].grow == 0.5f && loaded.waits.size() == size_t(UNITS));
	KT1_CHECK(Saved(loaded) == now);
}
