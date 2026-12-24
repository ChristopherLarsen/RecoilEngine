/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Shields core cases (LUA-FREE S22): cmb_shields.lua's rules, numbers worked by hand from the Lua.

#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/Shields/ShieldState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using namespace KT1::Core::Shields;

struct Pos { float x, y, z; int32_t ally; int32_t team; };

class World final : public ShieldWorld {
public:
	std::map<int32_t, Pos> units;
	std::map<std::string, float> armour;   // "class:type"
	bool Position(int32_t u, float (&p)[3]) override {
		auto it = units.find(u);
		if (it == units.end()) return false;
		p[0] = it->second.x; p[1] = it->second.y; p[2] = it->second.z;
		return true;
	}
	bool MidPosition(int32_t u, float (&p)[3]) override { return Position(u, p); }
	int32_t AllyTeam(int32_t u) override { return units.count(u) ? units[u].ally : NONE; }
	bool TeamsAllied(int32_t a, int32_t b) override { return units[a].ally == units[b].ally; }
	float ArmourMult(const std::string& a, const std::string& t) override {
		auto it = armour.find(a + ":" + t);
		return it == armour.end() ? 1.0f : it->second;
	}
};

constexpr int32_t BUBBLE = 1, PERSONAL = 2;

ShieldState Make() {
	ShieldState s;
	s.stepsPerSecond = 30;
	s.values.rechargeDefault = 10;
	s.values.spillDefault = 0.25f;
	s.defs.resize(3);
	s.hasDef.assign(3, false);
	ShieldDef& b = s.defs[BUBBLE];
	b.kind = Kind::Bubble; b.max = 1000; b.radius = 100; b.regen = 30; b.regenDelay = 2; b.recharge = 4;
	b.drainRecharge = 6; b.upkeep = 10; b.absorb = {{"laser", 0.5f}}; b.armour = "light";
	s.hasDef[BUBBLE] = true;
	ShieldDef& p = s.defs[PERSONAL];
	p.kind = Kind::Personal; p.max = 200; p.regenDelay = 1;
	s.hasDef[PERSONAL] = true;
	return s;
}

} // namespace

KT1_CASE("SHD-ASSIST", "08-027: a shield's own assist multiplier sets health per unit of work") {
	ShieldDef d;
	d.regen = 30;
	KT1_CHECK(d.AssistPerWork() < 0);
	d.assistMult = 60;
	KT1_CHECK(d.AssistPerWork() == 0.5f);
	d.assistMult = 10;
	KT1_CHECK(d.AssistPerWork() == 3);
	d.assistMult = 0;
	KT1_CHECK(d.AssistPerWork() == 0);
}

KT1_CASE("SHD-ABSORB", "CMB-010 R2, R3, R5: absorb multiplier, else armour; a direct hit passes nothing; a hit restarts regen") {
	ShieldState s = Make();
	World w;
	w.units[5] = {0, 0, 0, 0, 0};
	w.armour["light:kinetic"] = 2;
	s.UnitCreated(5, BUBBLE);
	AbsorbResult r = Absorb(s, *s.Find(5), 100, "laser", 10, true, 9, w);
	KT1_CHECK_EQ(r.passed, 0.0f);
	KT1_CHECK_EQ(r.take, 50.0f);
	KT1_CHECK_EQ(s.Find(5)->health, 950.0f);
	KT1_CHECK_EQ(s.Find(5)->regenAt, 10 + 60);
	r = Absorb(s, *s.Find(5), 100, "kinetic", 11, false, 9, w);
	KT1_CHECK_EQ(r.passed, 100.0f);
	KT1_CHECK_EQ(r.take, 200.0f);
	KT1_CHECK_EQ(s.Find(5)->health, 750.0f);
}

KT1_CASE("SHD-COLLAPSE", "CMB-009 R3, R4: a hit to 0 collapses; back after max(recharge, drain recharge) at full health") {
	ShieldState s = Make();
	World w;
	w.units[5] = {0, 0, 0, 0, 0};
	s.UnitCreated(5, BUBBLE);
	const AbsorbResult r = Absorb(s, *s.Find(5), 1500, "kinetic", 100, true, NONE, w);
	KT1_CHECK_EQ(r.lost, 1000.0f);
	Shield& sh = *s.Find(5);
	KT1_CHECK(!sh.up && sh.collapsed && sh.reason == Reason::Collapsed);
	KT1_CHECK_EQ(sh.upAt, 100 + 180);   // max(4, 6) s
	StepInputs in;
	in.upkeepRequested = true;
	for (int32_t f = 101; f < 280; ++f) StepShield(s, sh, f, in);
	KT1_CHECK(!sh.up);
	const uint8_t ev = StepShield(s, sh, 280, in);
	KT1_CHECK(sh.up && (ev & static_cast<uint8_t>(StepEvent::Up)));
	KT1_CHECK_EQ(sh.health, 1000.0f);
}

KT1_CASE("SHD-SPILL", "CMB-010 R5, R6: spill to allied overlapping bubbles; a direct hit after a spill from the same attacker gives it back") {
	ShieldState s = Make();
	World w;
	w.units[5] = {0, 0, 0, 0, 0};
	w.units[6] = {150, 0, 0, 0, 0};   // overlaps 5 (150 < 200)
	w.units[7] = {400, 0, 0, 0, 0};   // too far
	w.units[8] = {-150, 0, 0, 1, 1};  // overlaps, enemy
	for (int32_t u : {5, 6, 7, 8}) s.UnitCreated(u, BUBBLE);
	KT1_CHECK_EQ(Hit(s, 5, 100, "kinetic", true, 3, 20, w), 0.0f);
	KT1_CHECK_EQ(s.Find(5)->health, 900.0f);
	KT1_CHECK_EQ(s.Find(6)->health, 975.0f);
	KT1_CHECK_EQ(s.Find(7)->health, 1000.0f);
	KT1_CHECK_EQ(s.Find(8)->health, 1000.0f);
	// the bubble that took it says so (a commander's speaks), nobody else, and no patch is asked for
	int spills = 0;
	for (const Note& n : s.notes) {
		spills += n.kind == NoteKind::Spill;
		KT1_CHECK(n.kind != NoteKind::Spill || n.unit == 6);
		KT1_CHECK(n.kind != NoteKind::MsgHit || n.unit == 5);
	}
	KT1_CHECK_EQ(spills, 1);
	// the same attacker hits 6 directly in the same step: the spill is given back, only the direct amount is lost
	Hit(s, 6, 100, "kinetic", true, 3, 20, w);
	KT1_CHECK_EQ(s.Find(6)->health, 900.0f);
	// and 5 already took a direct hit from 3 this step: no spill back from 6
	KT1_CHECK_EQ(s.Find(5)->health, 900.0f);
}

KT1_CASE("SHD-DS40-SPILL-UNTYPED", "DS-000040: spill reaches a neighbour as its own type, not with the incoming type's armour multiplier") {
	ShieldState s = Make();
	World w;
	w.armour["light:surge"] = 0.25f;
	w.units[5] = {0, 0, 0, 0, 0};
	w.units[6] = {150, 0, 0, 0, 0};
	for (int32_t u : {5, 6}) s.UnitCreated(u, BUBBLE);
	Hit(s, 5, 100, "surge", true, 3, 20, w);
	KT1_CHECK_EQ(s.Find(5)->health, 975.0f);   // the direct hit still takes the armour: 100 x 0.25
	KT1_CHECK_EQ(s.Find(6)->health, 975.0f);   // the spill does not: 0.25 x 100, not x 0.25 again
	Hit(s, 5, 100, "laser", true, 4, 21, w);   // the absorb table applies to the direct hit only
	KT1_CHECK_EQ(s.Find(6)->health, 950.0f);
}

KT1_CASE("SHD-BLAST", "CMB-010 v6 R4, R8: a blast reached from outside absorbs once; units under it are spared that") {
	ShieldState s = Make();
	World w;
	w.units[5] = {0, 0, 0, 0, 0};      // the bubble, radius 100
	w.units[20] = {80, 0, 0, 0, 0};    // under the bubble
	w.units[21] = {130, 0, 0, 0, 0};   // not under it
	s.UnitCreated(5, BUBBLE);
	Blast b;
	b.x = 150; b.r = 80; b.amount = 300; b.dtype = "kinetic"; b.ally = 1; b.attacker = 9;
	BlastAbsorb(s, b, 40, w);
	float got = -1;
	KT1_CHECK(b.Got(5, &got));
	KT1_CHECK_EQ(got, 300.0f);
	KT1_CHECK_EQ(s.Find(5)->health, 700.0f);
	KT1_CHECK_EQ(Shelter(s, b, 20, 300, w), 0.0f);
	KT1_CHECK_EQ(Shelter(s, b, 21, 300, w), 300.0f);
	// a second burst of the same blast: absorbed once only
	BlastAbsorb(s, b, 40, w);
	KT1_CHECK_EQ(s.Find(5)->health, 700.0f);
}

KT1_CASE("SHD-BLAST-EVERY-ARMY", "DS-000012: a death or crash blast (every army) is absorbed by own and enemy bubbles and shelters units under them") {
	for (const int32_t bubbleAlly : {0, 1}) {   // the dying unit's ally is 1: an enemy bubble, then its own
		ShieldState s = Make();
		World w;
		w.units[5] = {0, 0, 0, bubbleAlly, bubbleAlly};
		w.units[20] = {80, 0, 0, bubbleAlly, bubbleAlly};   // under the bubble
		w.units[21] = {130, 0, 0, 1, 1};                    // not under it
		s.UnitCreated(5, BUBBLE);
		Blast b;
		b.x = 150; b.r = 80; b.amount = 300; b.dtype = "ordinary"; b.ally = EVERY_ARMY; b.attacker = 9;
		BlastAbsorb(s, b, 40, w);
		KT1_CHECK_EQ(s.Find(5)->health, 700.0f);
		KT1_CHECK_EQ(Shelter(s, b, 20, 300, w), 0.0f);
		KT1_CHECK_EQ(Shelter(s, b, 21, 300, w), 300.0f);
	}
	// NONE still meets no bubble
	ShieldState s = Make();
	World w;
	w.units[5] = {0, 0, 0, 0, 0};
	s.UnitCreated(5, BUBBLE);
	Blast b;
	b.x = 150; b.r = 80; b.amount = 300; b.dtype = "ordinary"; b.ally = NONE;
	BlastAbsorb(s, b, 40, w);
	KT1_CHECK_EQ(s.Find(5)->health, 1000.0f);
}

KT1_CASE("SHD-BLAST-OC", "original shield.lua: an overcharge blast does its structure damage to a structure bubble, its full damage to a mobile one") {
	ShieldState s = Make();
	World w;
	w.units[5] = {0, 0, 0, 0, 0};
	w.units[6] = {0, 0, 400, 0, 0};
	s.UnitCreated(5, BUBBLE);
	s.UnitCreated(6, BUBBLE);
	s.defs[BUBBLE].structure = true;
	Blast b;
	b.x = 150; b.r = 80; b.amount = 900; b.vsStructure = 800; b.dtype = "overcharge"; b.ally = 1; b.attacker = 9;
	BlastAbsorb(s, b, 40, w);
	KT1_CHECK_EQ(s.Find(5)->health, 200.0f);
	s.defs[BUBBLE].structure = false;
	Blast m;
	m.x = 150; m.z = 400; m.r = 80; m.amount = 900; m.vsStructure = 800; m.dtype = "overcharge"; m.ally = 1; m.attacker = 9;
	BlastAbsorb(s, m, 40, w);
	KT1_CHECK_EQ(s.Find(6)->health, 100.0f);
}

KT1_CASE("SHD-PARITY-D18-OC", "D18: overcharge takes structureDamage (800) off a structure's shield, commandDamage (400) off a commander's") {
	for (const bool command: {false, true}) {
		ShieldState s = Make();
		s.defs[BUBBLE].structure = !command;
		s.defs[BUBBLE].command = command;
		World w;
		w.units[5] = {0, 0, 0, 0, 0};
		s.UnitCreated(5, BUBBLE);
		Blast b;
		b.x = 150; b.r = 80; b.amount = 5000; b.dtype = "overcharge"; b.ally = 1; b.attacker = 9;
		b.vsStructure = 800; b.vsCommand = 400;   // PARITY:D18 the original commander's Overcharge block
		BlastAbsorb(s, b, 40, w);
		KT1_CHECK_EQ(s.Find(5)->health, command ? 600.0f : 200.0f);
	}
}

KT1_CASE("SHD-PARITY-ALLY-SKIP", "shield.lua OnCollisionCheck: own and allied shots pass a bubble; only an enemy blast is absorbed") {
	for (const int32_t ally: {0, 1}) {
		ShieldState s = Make();
		World w;
		w.units[5] = {0, 0, 0, 0, 0};   // the bubble's owner, ally team 0
		s.UnitCreated(5, BUBBLE);
		Blast b;
		b.x = 150; b.r = 80; b.amount = 300; b.dtype = "kinetic"; b.ally = ally; b.attacker = 9;
		BlastAbsorb(s, b, 40, w);
		KT1_CHECK_EQ(s.Find(5)->health, ally == 0 ? 1000.0f : 700.0f);
	}
}

KT1_CASE("SHD-BLAST-PAIR", "CMB-010-M: one unit under two bubbles, reached from outside: both stop the blast and pay, the unit is spared (moho/sim/CDamage.cpp:627-692, 702-718, 903-915)") {
	ShieldState s = Make();
	World w;
	w.units[5] = {0, 0, 0, 0, 0};
	w.units[6] = {0, 0, 120, 0, 0};
	w.units[20] = {10, 0, 60, 0, 0};    // under both
	s.UnitCreated(5, BUBBLE);
	s.UnitCreated(6, BUBBLE);
	Blast b;
	b.x = 110; b.z = 60; b.r = 100; b.amount = 300; b.dtype = "kinetic"; b.ally = 1;
	BlastAbsorb(s, b, 40, w);
	KT1_CHECK_EQ(s.Find(5)->health, 700.0f);
	KT1_CHECK_EQ(s.Find(6)->health, 700.0f);
	KT1_CHECK_EQ(Shelter(s, b, 20, 300, w), 0.0f);
}

KT1_CASE("SHD-BLAST-SPILL", "CO9B (lua/shield.lua:511-521, 554-581, 637-663): a blast on one bubble spills to the allied bubbles overlapping it; one the blast reaches too takes its own hit and no share") {
	const auto Three = [](World& w) {
		ShieldState s = Make();
		w.units[5] = {0, 0, 0, 0, 0};
		w.units[6] = {-150, 0, 0, 0, 0};   // overlaps 5, out of the blast's reach
		w.units[7] = {0, 0, -400, 0, 0};   // apart
		w.units[8] = {0, 0, 150, 1, 1};    // overlaps, the attacker's own side
		for (int32_t u : {5, 6, 7, 8}) s.UnitCreated(u, BUBBLE);
		return s;
	};
	const auto Shell = [](float x, float amount) {
		Blast b;
		b.x = x; b.r = 30; b.amount = amount; b.dtype = "kinetic"; b.ally = 1; b.attacker = 9;
		return b;
	};
	{
		World w; ShieldState s = Three(w);
		Blast b = Shell(120, 200);
		BlastAbsorb(s, b, 40, w);
		KT1_CHECK_EQ(s.Find(5)->health, 800.0f);
		KT1_CHECK_EQ(s.Find(6)->health, 950.0f);    // 0.25 x 200
		KT1_CHECK_EQ(s.Find(7)->health, 1000.0f);
		KT1_CHECK_EQ(s.Find(8)->health, 1000.0f);
		BlastAbsorb(s, b, 40, w);                   // absorbed once, spilled once
		KT1_CHECK_EQ(s.Find(6)->health, 950.0f);
	}
	{	// it reaches both, whichever comes first: 200 each
		World w; ShieldState s = Three(w);
		w.units[6].x = 150; w.units[6].z = 100;
		Blast b = Shell(110, 200);
		b.z = -30; b.r = 60;
		BlastAbsorb(s, b, 40, w);
		KT1_CHECK_EQ(s.Find(5)->health, 800.0f);
		KT1_CHECK_EQ(s.Find(6)->health, 800.0f);
	}
	{	// the share of an earlier hit of the same attacker in the same step is given back
		World w; ShieldState s = Three(w);
		Hit(s, 6, 100, "kinetic", true, 9, 40, w);
		KT1_CHECK_EQ(s.Find(5)->health, 975.0f);
		Blast b = Shell(120, 200);
		BlastAbsorb(s, b, 40, w);
		KT1_CHECK_EQ(s.Find(5)->health, 800.0f);
		KT1_CHECK_EQ(s.Find(6)->health, 900.0f);
	}
	{	// more than the bubble has left: its share is of the whole
		World w; ShieldState s = Three(w);
		s.Find(5)->health = 100;
		Blast b = Shell(120, 200);
		BlastAbsorb(s, b, 40, w);
		KT1_CHECK(!s.Find(5)->up);
		KT1_CHECK_EQ(s.Find(6)->health, 950.0f);    // 0.25 x 200: both parts of the hit spill (moho/sim/CDamage.cpp:869-908)
	}
	{	// from inside: hurt and shared as from outside
		World w; ShieldState s = Three(w);
		Blast b = Shell(20, 200);
		BlastAbsorb(s, b, 40, w);
		KT1_CHECK_EQ(s.Find(5)->health, 800.0f);
		KT1_CHECK_EQ(s.Find(6)->health, 950.0f);
	}
	{	// by nobody, or of 1 or less: no share
		for (const bool nobody : {true, false}) {
			World w; ShieldState s = Three(w);
			Blast b = Shell(120, nobody ? 200.0f : 1.0f);
			if (nobody) b.attacker = NONE;
			BlastAbsorb(s, b, 40, w);
			KT1_CHECK_EQ(s.Find(6)->health, 1000.0f);
		}
	}
}

KT1_CASE("SHD-SPILL-LAUNCHER-GONE", "a blast whose launcher is gone still spills: the projectile itself did it (lua/sim/Projectile.lua:341-347, lua/shield.lua:637-663)") {
	ShieldState s = Make();
	World w;
	w.units[5] = {0, 0, 0, 0, 0};
	w.units[6] = {-150, 0, 0, 0, 0};    // overlaps 5, out of reach
	s.UnitCreated(5, BUBBLE);
	s.UnitCreated(6, BUBBLE);
	Blast b;
	b.x = 150; b.r = 80; b.amount = 200; b.dtype = "ordinary"; b.ally = 1; b.attacker = 77;   // no such unit
	BlastAbsorb(s, b, 40, w);
	KT1_CHECK_EQ(s.Find(5)->health, 800.0f);
	KT1_CHECK_EQ(s.Find(6)->health, 950.0f);   // 0.25 x 200
}

KT1_CASE("SHD-BLAST-INSIDE", "a blast whose centre a bubble holds hurts it in full and is not stopped by it (moho/sim/CDamage.cpp:654-661, 859-901); another bubble it reaches takes it") {
	ShieldState s = Make();
	World w;
	w.units[5] = {0, 0, 0, 0, 0};
	w.units[6] = {0, 0, 210, 0, 0};    // no overlap, its edge 110 from 5
	w.units[20] = {30, 0, 60, 0, 0};   // under 5
	s.UnitCreated(5, BUBBLE);
	s.UnitCreated(6, BUBBLE);
	Blast b;
	b.z = 90; b.r = 60; b.amount = 300; b.dtype = "kinetic"; b.ally = 1; b.attacker = 9;
	BlastAbsorb(s, b, 40, w);
	KT1_CHECK_EQ(s.Find(5)->health, 700.0f);
	KT1_CHECK_EQ(s.Find(6)->health, 700.0f);
	KT1_CHECK_EQ(Shelter(s, b, 20, 300, w), 300.0f);
}

KT1_CASE("SHD-BLAST-WRECKS", "a bubble shelters a wreck or a prop by its position as it shelters a unit, and pays once for all of them (moho/sim/CDamage.cpp:702-718, 888, 903-915)") {
	ShieldState s = Make();
	World w;
	w.units[5] = {0, 0, 0, 0, 0};      // the bubble, radius 100, health 1000
	w.units[20] = {80, 0, 0, 0, 0};
	s.UnitCreated(5, BUBBLE);
	Blast b;
	b.x = 150; b.r = 80; b.amount = 1500; b.dtype = "ordinary"; b.ally = EVERY_ARMY; b.attacker = 9;
	BlastAbsorb(s, b, 40, w);
	const float under[3] = {80, 0, 0}, beside[3] = {90, 0, 0}, out[3] = {130, 0, 0};
	for (int k = 0; k < 3; ++k) {
		KT1_CHECK_EQ(ShelterAt(s, b, under, 1500, w), 500.0f);                    // what its health could not stop
		KT1_CHECK_EQ(ShelterAt(s, b, beside, 1500, w), 500.0f);
		KT1_CHECK_EQ(Shelter(s, b, 20, 1500, w), 500.0f);
		KT1_CHECK_EQ(ShelterAt(s, b, out, 1500, w), 1500.0f);
	}
	KT1_CHECK_EQ(s.Find(5)->health <= 0, true);
	Blast c = Blast();
	c.x = 150; c.r = 80; c.amount = 300; c.dtype = "ordinary"; c.ally = EVERY_ARMY; c.attacker = 9;
	ShieldState t = Make();
	t.UnitCreated(5, BUBBLE);
	BlastAbsorb(t, c, 40, w);
	for (int k = 0; k < 3; ++k) KT1_CHECK_EQ(ShelterAt(t, c, under, 300, w), 0.0f);
	KT1_CHECK_EQ(t.Find(5)->health, 700.0f);                                    // once, however many are under it
}

KT1_CASE("SHD-CRASH-ANY-SIDE", "a falling aircraft strikes the first bubble whose surface it crosses, in or out, its own side's too (lua/shield.lua:736-745, before the armies are asked)") {
	ShieldState s = Make();
	World w;
	w.units[5] = {0, 0, 0, 0, 0};      // the bubble, radius 100
	w.units[20] = {0, 300, 0, 0, 0};   // the aircraft, same army
	w.units[21] = {0, 300, 0, 1, 1};   // one of another
	s.UnitCreated(5, BUBBLE);
	const float high[3] = {0, 150, 0}, low[3] = {0, 50, 0}, lower[3] = {0, 20, 0}, under[3] = {0, -150, 0}, aside[3] = {150, 150, 0}, down[3] = {150, 0, 0};
	for (const int32_t plane : {20, 21}) {
		float at[3] = {}, n[3] = {};
		KT1_CHECK_EQ(CrashCrossing(s, plane, high, low, w, at, n), 5);
		KT1_CHECK(std::fabs(at[1] - 100.0f) < 0.01f && std::fabs(n[1] - 1.0f) < 0.001f);
		KT1_CHECK_EQ(CrashCrossing(s, plane, low, lower, w, at, n), NONE);        // stays inside
		KT1_CHECK_EQ(CrashCrossing(s, plane, lower, under, w, at, n), 5);         // out below
		KT1_CHECK(std::fabs(at[1] + 100.0f) < 0.01f && std::fabs(n[1] + 1.0f) < 0.001f);
		KT1_CHECK_EQ(CrashCrossing(s, plane, aside, down, w, at, n), NONE);       // past it
	}
	Hit(s, 5, 100, "", false, 20, 30, w);                                      // the strike itself asks no side either
	KT1_CHECK_EQ(s.Find(5)->health, 900.0f);
	s.Find(5)->up = false;
	float at[3] = {}, n[3] = {};
	KT1_CHECK_EQ(CrashCrossing(s, 20, high, low, w, at, n), NONE);
}

KT1_CASE("SHD-BLAST-MARGIN", "a bubble still shelters from a blast that begins up to 0.1 map units inside it, and not from one further in (moho/sim/CDamage.cpp:654-661)") {
	for (const float in : {0.5f, 1.0f}) {
		ShieldState s = Make();
		World w;
		w.units[5] = {0, 0, 0, 0, 0};
		s.UnitCreated(5, BUBBLE);
		Blast b;
		b.x = 100 - in; b.r = 80; b.amount = 300; b.dtype = "ordinary"; b.ally = EVERY_ARMY; b.attacker = 9;
		BlastAbsorb(s, b, 40, w);
		const float under[3] = {80, 0, 0};
		KT1_CHECK_EQ(ShelterAt(s, b, under, 300, w), in < 0.8f ? 0.0f : 300.0f);
		KT1_CHECK_EQ(s.Find(5)->health, 700.0f);
	}
}

KT1_CASE("SHD-NUKE-RING", "a slow warhead's ring (lua/sim/NukeDamage.lua:46-51; moho/sim/CDamage.cpp:627-692, 728-836): a bubble shelters what is under it and is not charged; what it cannot stop breaks it as the ring first reaches it; one that holds the centre does neither") {
	const auto Ring = [](float amount) {
		Blast b;
		b.x = 150; b.r = 80; b.amount = amount; b.dtype = "ordinary"; b.ally = EVERY_ARMY; b.attacker = 9;
		return b;
	};
	const auto Two = [](World& w) {
		ShieldState s = Make();
		w.units[5] = {0, 0, 0, 0, 0};       // its edge is 50 from the centre
		w.units[6] = {-150, 0, 0, 0, 0};    // overlaps 5, out of reach
		w.units[20] = {80, 0, 0, 0, 0};     // under 5
		w.units[21] = {130, 0, 0, 0, 0};    // open
		s.UnitCreated(5, BUBBLE);
		s.UnitCreated(6, BUBBLE);
		return s;
	};
	{	// the outer zone's: less than the bubble has
		World w; ShieldState s = Two(w);
		Blast b = Ring(400);
		RingAbsorb(s, b, 40, 40, w);
		KT1_CHECK_EQ(s.Find(5)->health, 1000.0f);
		KT1_CHECK_EQ(s.Find(6)->health, 1000.0f);
		KT1_CHECK_EQ(Shelter(s, b, 20, 400, w), 0.0f);
		KT1_CHECK_EQ(Shelter(s, b, 21, 400, w), 400.0f);
	}
	{	// the core's: 1000 stopped, the rest breaks the bubble and spills
		World w; ShieldState s = Two(w);
		Blast b = Ring(3000);
		RingAbsorb(s, b, 40, 40, w);
		KT1_CHECK(!s.Find(5)->up);
		KT1_CHECK_EQ(s.Find(6)->health, 500.0f);   // 0.25 x 2000
		KT1_CHECK_EQ(Shelter(s, b, 20, 3000, w), 2000.0f);
	}
	{	// each of two bubbles over the other's centre shelters it too (CDamage.cpp:702-718)
		World w; ShieldState s = Two(w);
		w.units[6] = {-60, 0, 0, 0, 0};
		Blast b = Ring(2500);
		b.r = 120;                                 // reaches both: their edges are 50 and 110 from the centre
		RingAbsorb(s, b, 40, 40, w);
		KT1_CHECK_EQ(s.Find(5)->health, 500.0f);   // 2500 less 1000 of each
		KT1_CHECK_EQ(s.Find(6)->health, 500.0f);
	}
	{	// the ring's inner edge is past the bubble's: it shelters still, and takes nothing
		World w; ShieldState s = Two(w);
		Blast b = Ring(3000);
		RingAbsorb(s, b, 60, 40, w);
		KT1_CHECK_EQ(s.Find(5)->health, 1000.0f);
		KT1_CHECK_EQ(Shelter(s, b, 20, 3000, w), 2000.0f);
	}
	{	// the centre under the bubble
		World w; ShieldState s = Two(w);
		Blast b = Ring(3000);
		b.x = 50;
		RingAbsorb(s, b, 10, 40, w);
		KT1_CHECK_EQ(s.Find(5)->health, 1000.0f);
		KT1_CHECK_EQ(Shelter(s, b, 20, 3000, w), 3000.0f);
	}
}

KT1_CASE("SHD-STATE", "CMB-009 R7, R8, R10: off and carried drop it; back after drain recharge; zero power decays to down") {
	ShieldState s = Make();
	s.UnitCreated(5, BUBBLE);
	Shield& sh = *s.Find(5);
	StepInputs in;
	in.upkeepRequested = true;
	in.active = false;
	KT1_CHECK(StepShield(s, sh, 10, in) & static_cast<uint8_t>(StepEvent::Down));
	KT1_CHECK(sh.reason == Reason::Off && sh.wantOn);
	in.active = true;
	StepShield(s, sh, 11, in);
	KT1_CHECK_EQ(sh.upAt, 11 + 180);
	StepShield(s, sh, 191, in);
	KT1_CHECK(sh.up);
	// zero power: decays over 5 s (DECAY_TIME) to down, then short until the store returns
	in.powerFraction = 0;
	KT1_CHECK(StepShield(s, sh, 200, in) & static_cast<uint8_t>(StepEvent::DecayStart));
	KT1_CHECK_EQ(sh.decaying, 350);
	KT1_CHECK(sh.health == 1000);
	for (int32_t f = 201; f < 350; ++f) StepShield(s, sh, f, in);
	KT1_CHECK(sh.up && sh.health > 0);
	StepShield(s, sh, 350, in);
	KT1_CHECK(!sh.up && sh.reason == Reason::Drained && sh.shortage);
	in.powerFraction = 1;
	in.returnLevel = false;
	StepShield(s, sh, 400, in);
	KT1_CHECK(sh.shortage && sh.upAt == NONE);
	in.returnLevel = true;
	StepShield(s, sh, 401, in);
	KT1_CHECK(!sh.shortage);
	KT1_CHECK_EQ(sh.upAt, 401 + 180);
	StepShield(s, sh, 581, in);
	KT1_CHECK(sh.up && sh.health == 0);
	StepShield(s, sh, 582, in);
	StepShield(s, sh, 640, in);
	KT1_CHECK(sh.health == 0);   // DS-000132: 60 steps of regeneration delay from the raise
	StepShield(s, sh, 641, in);
	KT1_CHECK(sh.health == 1);
}

KT1_CASE("SHD-RAISE-REGEN-DELAY", "DS-000132: a damaged bubble switched off and on comes back at its health and waits the regeneration delay") {
	ShieldState s = Make();
	s.UnitCreated(5, BUBBLE);
	Shield& sh = *s.Find(5);
	sh.health = 400;
	StepInputs in;
	in.active = false;
	StepShield(s, sh, 10, in);
	in.active = true;
	StepShield(s, sh, 11, in);
	StepShield(s, sh, 191, in);
	KT1_CHECK(sh.up && sh.health == 400 && sh.regenAt == 251);
	StepShield(s, sh, 250, in);
	KT1_CHECK(sh.health == 400);
	StepShield(s, sh, 251, in);
	KT1_CHECK(sh.health == 401);
}

KT1_CASE("SHD-INITIAL-STATE", "08-036/043: no protection before completion or installation of the required upgrade") {
	ShieldState s = Make();
	s.defs[PERSONAL].byUpgrade = true;
	s.UnitCreated(5, BUBBLE, true);
	s.UnitCreated(6, PERSONAL);
	for (const int unit: {5, 6}) {
		Shield& sh = *s.Find(unit);
		KT1_CHECK(!sh.up && sh.wantOn);
		StepInputs in;
		in.active = false;
		StepShield(s, sh, 1, in);
		KT1_CHECK(!sh.up);
		in.active = true;
		StepShield(s, sh, 2, in);
		StepShield(s, sh, 182, in);
		KT1_CHECK(sh.up && sh.health == s.defs[sh.def].max);
	}
}

KT1_CASE("SHD-TOGGLE-COOLDOWN", "08-044/046/057: a toggle or a ride cannot shorten a collapse") {
	for (const bool carried: {false, true}) {
		ShieldState s = Make();
		s.defs[BUBBLE].recharge = 15;
		s.UnitCreated(5, BUBBLE);
		Shield& sh = *s.Find(5);
		Collapse(s, sh, 10);
		StepInputs in;
		in.upkeepRequested = true;
		in.active = carried;
		in.carried = carried;
		StepShield(s, sh, 11, in);
		in.active = true;
		in.carried = false;
		StepShield(s, sh, 12, in);
		StepShield(s, sh, 459, in);
		KT1_CHECK(!sh.up && sh.upAt == 460);
		StepShield(s, sh, 460, in);
		KT1_CHECK(sh.up && sh.reason == Reason::None && sh.health == 1000);
	}
}

KT1_CASE("SHD-STORE-EMPTY", "eco-shield-stall: an empty energy store starves the shield even with part of its power coming in (original: EnergyDepleted at stored ratio 0)") {
	ShieldState s = Make();
	s.UnitCreated(5, BUBBLE);
	Shield& sh = *s.Find(5);
	StepInputs in;
	in.upkeepRequested = true;
	in.active = false;
	StepShield(s, sh, 1, in);
	in.active = true;
	StepShield(s, sh, 2, in);
	StepShield(s, sh, 182, in);
	KT1_CHECK(sh.up);
	in.powerFraction = 0.9f;               // some income, store at zero
	in.depleted = true;
	KT1_CHECK(StepShield(s, sh, 200, in) & static_cast<uint8_t>(StepEvent::DecayStart));
	for (int32_t f = 201; f <= 350; ++f) StepShield(s, sh, f, in);
	KT1_CHECK(!sh.up && sh.reason == Reason::Drained && sh.shortage);
	StepShield(s, sh, 360, in);
	KT1_CHECK(sh.shortage && sh.upAt == NONE);   // stays down while the store is empty
	in.depleted = false;                         // the store is back at the return level
	StepShield(s, sh, 361, in);
	KT1_CHECK(!sh.shortage && sh.upAt == 361 + 180);
	// part power with a store left is not a stall
	in.powerFraction = 0.5f;
	StepShield(s, sh, 541, in);
	KT1_CHECK(sh.up);
	StepShield(s, sh, 542, in);
	KT1_CHECK(sh.up && sh.decaying == NONE);
}

KT1_CASE("SHD-RETURN-STORE", "08-038/050: restart the charge when the store recovers and stop flicker while off") {
	ShieldState s = Make();
	s.UnitCreated(5, BUBBLE);
	Shield& sh = *s.Find(5);
	StepInputs in;
	in.upkeepRequested = true;
	in.powerFraction = 0;
	StepShield(s, sh, 1, in);
	in.active = false;
	StepShield(s, sh, 2, in);
	KT1_CHECK(sh.decaying == NONE);
	const float before = sh.health;
	in.active = true;
	in.powerFraction = 1;
	in.returnLevel = false;
	KT1_CHECK(NeedsReturnLevel(sh, in));
	StepShield(s, sh, 3, in);
	StepShield(s, sh, 200, in);
	KT1_CHECK(!sh.up && sh.shortage);
	in.returnLevel = true;
	StepShield(s, sh, 201, in);
	KT1_CHECK(sh.upAt == 381);
	in.powerFraction = 0;
	StepShield(s, sh, 350, in);
	in.powerFraction = 1;
	StepShield(s, sh, 360, in);
	StepShield(s, sh, 381, in);
	KT1_CHECK(!sh.up && sh.upAt == 540);
	StepShield(s, sh, 540, in);
	KT1_CHECK(sh.up && sh.health == before);
}

KT1_CASE("SHD-DOWN-SPILL", "08-040: an inactive bubble cannot pass a hit on to its neighbour") {
	ShieldState s = Make();
	World w;
	w.units[5] = {0, 0, 0, 0, 0};
	w.units[6] = {150, 0, 0, 0, 0};
	s.UnitCreated(5, BUBBLE);
	s.UnitCreated(6, BUBBLE);
	Collapse(s, *s.Find(5), 10);
	KT1_CHECK(Hit(s, 5, 100, "kinetic", true, 3, 20, w) == 100);
	KT1_CHECK(s.Find(6)->health == 1000);
}

KT1_CASE("SHD-REGEN", "CMB-009 R6: regen_rate per second after the delay, scaled by the power fraction") {
	ShieldState s = Make();
	World w;
	w.units[5] = {0, 0, 0, 0, 0};
	s.UnitCreated(5, BUBBLE);
	Absorb(s, *s.Find(5), 100, "kinetic", 0, false, NONE, w);
	Shield& sh = *s.Find(5);
	StepInputs in;
	in.upkeepRequested = true;
	in.powerFraction = 0.5f;
	StepShield(s, sh, 59, in);
	KT1_CHECK_EQ(sh.health, 900.0f);
	StepShield(s, sh, 60, in);
	KT1_CHECK_EQ(sh.health, 900.0f + 30.0f * 0.5f / 30.0f);
}

KT1_CASE("SHD-PERSONAL-TOPUP", "CMB-011: a personal shield passes the excess; TopUp fills an up shield only") {
	ShieldState s = Make();
	World w;
	s.UnitCreated(9, PERSONAL);
	KT1_CHECK_EQ(PersonalHit(s, *s.Find(9), 150, "kinetic", 5, 7, w), 0.0f);
	KT1_CHECK_EQ(s.Find(9)->health, 50.0f);
	KT1_CHECK_EQ(PersonalHit(s, *s.Find(9), 80, "kinetic", 6, 7, w), 30.0f);
	KT1_CHECK(!s.Find(9)->up);
	KT1_CHECK_EQ(TopUp(s, 9, 50, 5), 0.0f);
	s.UnitCreated(10, PERSONAL);
	PersonalHit(s, *s.Find(10), 100, "kinetic", 5, 7, w);
	KT1_CHECK_EQ(TopUp(s, 10, 500, 5), 100.0f);
	float room = 0, max = 0;
	KT1_CHECK(!Room(s, 10, room, max));
}

KT1_CASE("SHD-PERSONAL-OVERKILL", "CMB-011: shield loss scales by absorb else armour, overkill by armour alone; self and FAF_AntiShield hits never overkill") {
	{   // scaling + collapse: armour kinetic=2, no absorb
		ShieldState s = Make();
		World w;
		w.units[9] = {0, 0, 0, 0, 0};
		s.defs[PERSONAL].armour = "light";
		w.armour["light:kinetic"] = 2;
		s.UnitCreated(9, PERSONAL);
		KT1_CHECK_EQ(PersonalHit(s, *s.Find(9), 80, "kinetic", 5, 7, w), 0.0f);
		KT1_CHECK_EQ(s.Find(9)->health, 40.0f);
		KT1_CHECK(s.Find(9)->up);
		KT1_CHECK_EQ(PersonalHit(s, *s.Find(9), 80, "kinetic", 6, 7, w), 120.0f);
		KT1_CHECK(!s.Find(9)->up && s.Find(9)->collapsed);
	}
	{   // absorb vs overkill split: absorb kinetic=0.5 shields the loss, armour kinetic=2 drives the overkill
		ShieldState s = Make();
		World w;
		w.units[9] = {0, 0, 0, 0, 0};
		s.defs[PERSONAL].armour = "light";
		s.defs[PERSONAL].absorb = {{"kinetic", 0.5f}};
		w.armour["light:kinetic"] = 2;
		s.UnitCreated(9, PERSONAL);
		KT1_CHECK_EQ(PersonalHit(s, *s.Find(9), 150, "kinetic", 5, 7, w), 100.0f);
		KT1_CHECK_EQ(s.Find(9)->health, 125.0f);
		KT1_CHECK(s.Find(9)->up);
	}
	{   // exemptions: the owner itself, and FAF_AntiShield overkill
		ShieldState s = Make();
		World w;
		w.units[9] = {0, 0, 0, 0, 0};
		s.UnitCreated(9, PERSONAL);
		KT1_CHECK_EQ(PersonalHit(s, *s.Find(9), 500, "kinetic", 5, 9, w), 0.0f);
		KT1_CHECK_EQ(s.Find(9)->health, 200.0f);
		KT1_CHECK(s.Find(9)->up && s.notes.empty());
		KT1_CHECK_EQ(PersonalHit(s, *s.Find(9), 500, "FAF_AntiShield", 6, 7, w), 0.0f);
		KT1_CHECK(!s.Find(9)->up && s.Find(9)->collapsed);
	}
}

KT1_CASE("SHD-CARRIED-PERSONAL", "shield-carried-personal: only a personal shield stays on while carried; bubbles and the rest go down") {
	KT1_CHECK(!OffWhenCarried(Kind::Personal));
	for (const Kind k : {Kind::Bubble, Kind::PersonalBubble, Kind::Transport, Kind::AntiArtillery, Kind::Czar, Kind::Other})
		KT1_CHECK(OffWhenCarried(k));
}

KT1_CASE("SHD-DS53-UP-ON-COMPLETION", "DS-000053: a constructed shield rises on its completion step; a later switch-off still waits drain recharge") {
	ShieldState s = Make();
	s.UnitCreated(5, BUBBLE, true);
	Shield& sh = *s.Find(5);
	KT1_CHECK(sh.reason == Reason::Building && sh.wantOn);
	StepInputs in;
	in.active = false;
	StepShield(s, sh, 1, in);
	KT1_CHECK(!sh.up && sh.reason == Reason::Building);
	in.active = true;
	KT1_CHECK(StepShield(s, sh, 2, in) & static_cast<uint8_t>(StepEvent::Up));
	KT1_CHECK(sh.up && sh.health == s.defs[sh.def].max);
	in.active = false;
	StepShield(s, sh, 3, in);
	KT1_CHECK(!sh.up && sh.reason == Reason::Off);
	in.active = true;
	StepShield(s, sh, 4, in);
	KT1_CHECK(!sh.up);
	KT1_CHECK_EQ(sh.upAt, 4 + 180);
	// short of power at completion: waits for the return level, then rises at once
	ShieldState t = Make();
	t.UnitCreated(6, BUBBLE, true);
	Shield& th = *t.Find(6);
	StepInputs low;
	low.active = true;
	low.upkeepRequested = true;
	low.powerFraction = 0;
	StepShield(t, th, 10, low);
	KT1_CHECK(!th.up);
	low.powerFraction = 1;
	low.returnLevel = true;
	StepShield(t, th, 20, low);
	KT1_CHECK(th.up);
}

KT1_CASE("SHD-TIER-HEAVY", "commander-shields-rest: an installed heavy-tier upgrade switches the shield to its tier's values (UAL0001 Shield 8000/30, recharge 75, upkeep 150; ShieldHeavy 25000/32, recharge 160, upkeep 250) and back on removal") {
	ShieldState s = Make();
	ShieldDef& p = s.defs[PERSONAL];
	p.max = 8000; p.regen = 30; p.regenDelay = 1; p.recharge = 75; p.drainRecharge = 5; p.upkeep = 150; p.radius = 3;
	const int32_t heavy = AddTier(s, PERSONAL, "SHIELD_HEAVY", 25000, 32, 1, 160, 5, 250, 3);
	KT1_CHECK(heavy == 3);
	KT1_CHECK(s.hasDef.size() == 4 && s.hasDef[heavy]);
	KT1_CHECK(s.defs[PERSONAL].tier == heavy && s.defs[PERSONAL].tierGate == "SHIELD_HEAVY");
	KT1_CHECK(s.defs[heavy].base == PERSONAL && s.defs[heavy].tier == NONE);
	KT1_CHECK(s.defs[heavy].kind == Kind::Personal);   // kind and the rest kept from the base
	s.UnitCreated(7, PERSONAL);
	Shield& sh = *s.Find(7);
	KT1_CHECK(sh.health == 8000);
	KT1_CHECK(!SetTier(s, sh, false));                   // not installed: stays on the base
	KT1_CHECK(SetTier(s, sh, true));
	KT1_CHECK(sh.def == heavy);
	KT1_CHECK(s.defs[sh.def].max == 25000 && s.defs[sh.def].regen == 32 && s.defs[sh.def].recharge == 160 && s.defs[sh.def].upkeep == 250);
	KT1_CHECK(sh.health == 8000);                        // kept; regeneration fills it to the new max
	KT1_CHECK(!SetTier(s, sh, true));
	sh.health = 20000;
	KT1_CHECK(SetTier(s, sh, false));                    // removed: back to the base, health capped at its max
	KT1_CHECK(sh.def == PERSONAL && sh.health == 8000);
	Shield bubble; bubble.def = BUBBLE;                  // a def with no tier never switches
	KT1_CHECK(!SetTier(s, bubble, true) && bubble.def == BUBBLE);
}

KT1_CASE("SHD-BUBBLE-MID", "DS-000169, PARITY: a personal bubble's hit sphere is centred at half the unit's height (UAL0303: 1.7 map units, so 6.8 elmos), the drawn centre stays; no unit height: the drawn centre") {
	ShieldState s = Make();
	ShieldDef& d = s.defs[PERSONAL];
	d.kind = Kind::PersonalBubble;
	d.radius = 10;
	d.height = 0;
	KT1_CHECK(d.HitHeight() == 0);
	d.sizeY = 13.6f;
	KT1_CHECK(d.HitHeight() == 6.8f && d.height == 0);
	const auto hit = [&](float up, float side) {
		const float dy = up - s.defs[PERSONAL].HitHeight();
		return dy * dy + side * side <= 10.0f * 10.0f;
	};
	KT1_CHECK(hit(12, 2) && hit(6.8f, 9) && !hit(-4, 0));   // a sphere at the feet misses the first two and takes the last
	const int32_t tier = AddTier(s, PERSONAL, "HEAVY", 100, 1, 1, 1, 1, 1, 10);
	KT1_CHECK(s.defs[tier].HitHeight() == 6.8f);
}

KT1_CASE("SHD-TIER-FIELD", "deputy-enhancements: a tier of another kind (UEL0301 Shield 26000/50, personal, to ShieldGeneratorField 52000/150, a bubble of size 20, which is a diameter: radius 10) switches the shield's kind, so it stops shots for others, and back on removal") {
	ShieldState s = Make();
	ShieldDef& p = s.defs[PERSONAL];
	p.max = 26000; p.regen = 50; p.regenDelay = 1; p.recharge = 170; p.drainRecharge = 5; p.upkeep = 500; p.radius = 3;
	const int32_t field = AddTier(s, PERSONAL, "SHIELD_FIELD", 52000, 150, 1, 215, 5, 1000, 10, Kind::Bubble, 2);
	KT1_CHECK(s.defs[field].kind == Kind::Bubble && s.defs[field].radius == 10 && s.defs[field].height == 2);
	KT1_CHECK(s.defs[PERSONAL].kind == Kind::Personal && s.defs[PERSONAL].tier == field && s.defs[PERSONAL].tierGate == "SHIELD_FIELD");
	s.UnitCreated(7, PERSONAL);
	Shield& sh = *s.Find(7);
	KT1_CHECK(SetTier(s, sh, true));
	KT1_CHECK(s.defs[sh.def].kind == Kind::Bubble && s.defs[sh.def].max == 52000 && s.defs[sh.def].upkeep == 1000);
	KT1_CHECK(sh.health == 26000);
	KT1_CHECK(SetTier(s, sh, false));
	KT1_CHECK(s.defs[sh.def].kind == Kind::Personal && sh.health == 26000);
}

KT1_CASE("SHD-CARRIED-RECHARGE", "a shield picked up while it recharges finishes the recharge aboard and then stays down; one up goes off at once") {
	ShieldState s = Make();
	s.UnitCreated(5, BUBBLE);
	Shield& sh = *s.Find(5);
	StepInputs in;
	in.upkeepRequested = true;
	in.powerFraction = 1;
	in.returnLevel = true;
	in.active = false;
	StepShield(s, sh, 10, in);
	in.active = true;
	StepShield(s, sh, 11, in);
	const int32_t rises = sh.upAt;
	in.carried = true;
	KT1_CHECK(FinishesAboard(sh, 50, in));
	StepShield(s, sh, 50, in);
	KT1_CHECK_EQ(sh.upAt, rises);
	KT1_CHECK(!FinishesAboard(sh, rises, in));
	StepShield(s, sh, rises, in);
	KT1_CHECK(!sh.up && sh.upAt == KT1::Core::Shields::NONE);
	in.carried = false;
	StepShield(s, sh, rises + 1, in);
	StepShield(s, sh, sh.upAt, in);
	KT1_CHECK(sh.up);
	in.carried = true;
	KT1_CHECK(!FinishesAboard(sh, rises + 2, in));
	sh.up = false;   // drained, then picked up: pays until the power is back, then off with no recharge
	sh.upAt = KT1::Core::Shields::NONE;
	sh.shortage = sh.wantOn = true;
	KT1_CHECK(FinishesAboard(sh, rises + 3, in));
	StepShield(s, sh, rises + 3, in);
	KT1_CHECK(!sh.shortage && sh.upAt == KT1::Core::Shields::NONE && !FinishesAboard(sh, rises + 4, in));
}
