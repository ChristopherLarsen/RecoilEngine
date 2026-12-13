/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core cases (LUA-FREE H06 part 2): the rule's saved part read back into a fresh one writes the same bytes;
// a cut chunk, an id out of range or order, a kind out of range, a per-piece list of another length and a broken event
// list are refused, and a refused load leaves nothing behind.

#include <cmath>
#include <limits>
#include <string>

#include "Game/KT1/Core/UnitAnim/UnitAnimSave.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using namespace KT1::Core::UnitAnim;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

constexpr int32_t ID_LIMIT = 100;

// a treaded tank mid-game: wheels turned, a weapon aimed and charging, asleep, odd floats (negative zero, a NaN)
UnitState Tank() {
	UnitState u;
	u.loco = L_TREADS; u.body = B_TERRAIN; u.spin = true; u.dust = true;
	u.locoWater = L_WAKE; u.transWant = true; u.transP = 0.4f; u.transDeg = 58; u.transTime = 3.1f;   // distinct, so a transposition in Put/Get cannot round-trip silently
	u.trails = T_DUST | T_TREADS; u.trailOn = T_DUST;
	u.wheels = {3, 4, 5}; u.wside = {1, -1, 1}; u.wang = {0.25f, -1.5f, 7.125f};
	u.base = 1; u.stride = 12.5f; u.wr = 2; u.h = 6;
	Weapon w;
	w.yaw = 8; w.pit = 9; w.turret = 8; w.barrel = 9; w.barrelb = -1; w.rest = 0.1f; w.yawRate = 2; w.pitchRate = 1.5f;
	w.tol = 0.05f; w.aimFrame = 1234; w.rested = false; w.glow = 11; w.charging = true;
	u.W = {w, Weapon()};
	u.lastFrame = 1290; u.wakeAt = 1293; u.idleTicks = 3; u.wakeTick = 41;
	u.first = false; u.sensed = true; u.sleeping = true; u.rollSentSet = true;
	u.px = 1024.5f; u.py = 37.25f; u.pz = -0.0f; u.hd = 3.0f; u.vs = 0.125f; u.dt = 0.1f; u.t = 129.3f;
	u.trailTk[0] = 128.9f;
	u.phase = 0.75f; u.cycle = 412.5f; u.pitch = std::numeric_limits<float>::quiet_NaN(); u.roll = -2.5f;
	u.tiltSet = true; u.tiltX = 1024.5f; u.tiltP = 1.5f;
	return u;
}

// a rotor aircraft with gear, tilt nacelles and fans
UnitState Copter() {
	UnitState u;
	u.loco = L_ROTOR; u.body = B_BANK; u.air = true; u.pfwd = true; u.wings = true;
	u.rotors = {2, 3}; u.rotSpun = {38, 0}; u.rotSet = {1, 0};
	u.jets = {7}; u.jetSpun = {60}; u.jetSet = {1};
	u.fans = {12}; u.fanSpun = {14}; u.fanSet = {1};
	u.gear = true; u.gearDown = true; u.gears = {5, 6};
	u.wingL = 10; u.wingR = 11; u.vmax = 4.5f; u.washAgl = 80;
	u.tilt = true; u.tiltWant = 90; u.tiltDeg = 45; u.tiltDegSet = true; u.tiltStill = false;
	u.layer = Y_AIR; u.inAir = true; u.land = false; u.agl = 120; u.liftSpin = 0.875f;
	u.legs = {20}; u.legOff = {0.5f}; u.legAng = {-0.25f}; u.plantHip = {0.125f}; u.kneeAng = {-0.375f}; u.feet = {21, -1};
	u.wakeAt = std::numeric_limits<int>::max();
	return u;
}

Saved Busy() {
	Saved s;
	s.luaDriven = true;
	s.tickMs = 140;
	s.unitCount = 350;
	s.ticks = 5000000000LL;
	s.events = {1, 3, 1024.5f, 37, -0.0f, 2, 40, 0, 0, 0};
	s.ids = {3, 40, 99};
	s.units = {Tank(), Copter(), UnitState()};
	return s;
}

std::string Bytes(const Saved& s) {
	Writer w;
	Save(s, w);
	return w.Bytes();
}

bool Reads(const std::string& bytes, Saved& out, int32_t idLimit = ID_LIMIT) {
	Reader r(bytes);
	return Load(out, r, idLimit) && r.Ok() && r.AtEnd();
}

} // namespace

KT1_CASE("UNITANIM-SAVE-ROUNDTRIP", "a loaded save writes the same bytes, field for field and bit for bit") {
	const Saved a = Busy();
	const std::string bytes = Bytes(a);
	Saved b;
	KT1_CHECK(Reads(bytes, b));
	KT1_CHECK(Bytes(b) == bytes);
	KT1_CHECK(b.ids == a.ids);
	KT1_CHECK(b.luaDriven && b.tickMs == 140 && b.unitCount == 350 && b.ticks == a.ticks);
	KT1_CHECK(b.units[0].W.size() == 2 && b.units[0].W[0].aimFrame == 1234 && b.units[0].W[0].charging);
	KT1_CHECK(b.units[0].locoWater == L_WAKE && b.units[0].transWant && b.units[0].transP == 0.4f && b.units[0].transDeg == 58 && b.units[0].transTime == 3.1f);
	KT1_CHECK(std::signbit(b.units[0].pz));   // the NaN pitch is covered by the byte compare (the build may assume no NaN)
	KT1_CHECK(b.units[1].wakeAt == std::numeric_limits<int>::max() && b.units[1].gears.size() == 2);
	// an empty rule (no unit registered yet) reads back too
	Saved none;
	const std::string empty = Bytes(Saved());
	KT1_CHECK(Reads(empty, none) && Bytes(none) == empty);
}

KT1_CASE("UNITANIM-SAVE-UNIT-BOUND", "a saved unit takes at least the bytes the count check assumes") {
	Saved one;
	one.ids = {0};
	one.units = {UnitState()};
	KT1_CHECK(Bytes(one).size() - Bytes(Saved()).size() >= MIN_UNIT_BYTES);
}

KT1_CASE("UNITANIM-SAVE-CUT", "a chunk cut short anywhere is refused and leaves nothing behind") {
	const std::string bytes = Bytes(Busy());
	for (size_t n = 0; n < bytes.size(); ++n) {
		const std::string cut = bytes.substr(0, n);
		Saved s = Busy();
		Reader r(cut);
		KT1_CHECK(!Load(s, r, ID_LIMIT));
		KT1_CHECK(s.ids.empty() && s.units.empty() && s.events.empty() && !s.luaDriven);
	}
}

KT1_CASE("UNITANIM-SAVE-REFUSE", "an id out of range or order, a kind out of range, a mismatched list, broken events are refused") {
	Saved s;
	// an id at the game's limit
	KT1_CHECK(!Reads(Bytes(Busy()), s, 99));
	// ids out of order, and twice
	Saved order = Busy();
	order.ids = {3, 99, 40};
	KT1_CHECK(!Reads(Bytes(order), s));
	Saved twice = Busy();
	twice.ids = {3, 40, 40};
	KT1_CHECK(!Reads(Bytes(twice), s));
	// a negative id
	Saved negative = Busy();
	negative.ids = {-1, 40, 99};
	KT1_CHECK(!Reads(Bytes(negative), s));
	// kinds out of range
	Saved loco = Busy();
	loco.units[0].loco = N_LOCO;
	KT1_CHECK(!Reads(Bytes(loco), s));
	Saved locoWater = Busy();
	locoWater.units[0].locoWater = N_LOCO;
	KT1_CHECK(!Reads(Bytes(locoWater), s));
	Saved body = Busy();
	body.units[1].body = -1;
	KT1_CHECK(!Reads(Bytes(body), s));
	Saved layer = Busy();
	layer.units[2].layer = N_LAYER;
	KT1_CHECK(!Reads(Bytes(layer), s));
	// a per-piece list of another length than its pieces
	Saved wheels = Busy();
	wheels.units[0].wang.pop_back();
	KT1_CHECK(!Reads(Bytes(wheels), s));
	Saved rotors = Busy();
	rotors.units[1].rotSet.push_back(0);
	KT1_CHECK(!Reads(Bytes(rotors), s));
	// a negative count
	Saved idle = Busy();
	idle.units[0].idleTicks = -1;
	KT1_CHECK(!Reads(Bytes(idle), s));
	// events: not whole events, and over the cap
	Saved part = Busy();
	part.events.push_back(1);
	KT1_CHECK(!Reads(Bytes(part), s));
	Saved over = Busy();
	over.events.assign(MAX_EVENTS + EVENT_SIZE, 0);
	KT1_CHECK(!Reads(Bytes(over), s));
	KT1_CHECK(s.ids.empty() && s.units.empty() && s.events.empty());
	// bytes past the end are the host's check (Reader::AtEnd): Load reads exactly what Save wrote
	const std::string longer = Bytes(Busy()) + std::string(1, '\0');
	Reader r(longer);
	KT1_CHECK(Load(s, r, ID_LIMIT) && !r.AtEnd());
}

KT1_CASE("UNITANIM-SAVE-PRESENTATION", "ram and link keep their state with no optional animation records") {
	Saved live;
	live.luaDriven = true;
	live.ramIds = {3};
	live.rams.resize(1);
	live.rams[0].pieces[RP_RAM] = 5;
	live.rams[0].s.wakeAt = 200;
	live.rams[0].s.cycles = 2;
	live.linkIds = {7};
	live.links.resize(1);
	live.links[0].pieces[0] = 1;
	live.links[0].cell = 32.0f;
	live.links[0].s.started = true;
	live.links[0].s.on[0] = true;

	const std::string bytes = Bytes(live);
	Saved restored;
	KT1_CHECK(Reads(bytes, restored) && Bytes(restored) == bytes);
	KT1_CHECK(restored.ids.empty() && restored.units.empty() && restored.radars.empty() && restored.works.empty());
	KT1_CHECK(restored.luaDriven && restored.ramIds == live.ramIds && restored.linkIds == live.linkIds);
	KT1_CHECK(restored.rams.size() == 1 && restored.rams[0].s.wakeAt == 200 && restored.rams[0].s.cycles == 2);
	KT1_CHECK(restored.links.size() == 1 && restored.links[0].cell == 32.0f && restored.links[0].s.on[0]);
}

KT1_CASE("UNITANIM-SAVE-ROCK", "a rocking hull (B_ROCK) keeps its body kind and rock amplitude through a save (03-086)") {
	Saved a;
	a.ids = {0};
	UnitState u;
	u.body = B_ROCK; u.rockAmp = 2.5f;   // DESIGN: test value, degrees
	a.units = {u};
	const std::string bytes = Bytes(a);
	Saved b;
	KT1_CHECK(Reads(bytes, b));
	KT1_CHECK(b.units.size() == 1 && b.units[0].body == B_ROCK && b.units[0].rockAmp == 2.5f);
	KT1_CHECK(Bytes(b) == bytes);
}
