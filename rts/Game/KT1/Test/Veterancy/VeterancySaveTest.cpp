/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Veterancy core cases (LUA-FREE H06 part 2): veterancy saved in a busy fight (levels and regeneration, shared
// damage with a dead attacker's share, a fixture cost, a capture under way, cargo that died before its transport) and
// loaded into a used state runs on bit for bit as the unbroken one does; another unit limit, lists out of order, and
// every cut of the chunk, are refused.

#include "../KT1Test.h"

#include "Game/KT1/Core/Veterancy/VetSave.h"

#include <map>
#include <string>
#include <utility>
#include <vector>

using namespace KT1::Core::Veterancy;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

namespace {

constexpr int32_t TANK = 0, CMD = 1, TRANSPORT = 2;   // unit defs
constexpr int32_t MAX_UNITS = 64;
constexpr int32_t SAVED_AT = 10;                      // the busy steps 0 .. this

struct FakeUnit {
	int32_t def = TANK, team = 0;
	float hp = 100, maxHp = 100;
	int32_t carrier = NONE;
	std::vector<int32_t> cargo;
};

struct FakeWorld : VetWorld {
	std::map<int32_t, FakeUnit> units;
	std::map<int32_t, VetMark> params;
	int shows = 0;
	bool ValidUnit(int32_t u) override { return units.count(u) != 0; }
	bool DeadUnit(int32_t) override { return false; }
	int32_t UnitDef(int32_t u) override { return units.count(u) ? units[u].def : NONE; }
	int32_t UnitTeam(int32_t u) override { return units.count(u) ? units[u].team : NONE; }
	bool Allied(int32_t a, int32_t b) override { return a == b; }
	bool Health(int32_t u, float& h, float& m) override { if (!units.count(u)) return false; h = units[u].hp; m = units[u].maxHp; return true; }
	bool BeingBuilt(int32_t, float&) override { return false; }
	int32_t Carrier(int32_t u) override { return units.count(u) ? units[u].carrier : NONE; }
	void Cargo(int32_t t, std::vector<int32_t>& out) override { if (units.count(t)) out = units[t].cargo; }
	void SetMaxHealth(int32_t u, float m) override { units[u].maxHp = m; }
	void SetHealth(int32_t u, float h) override { units[u].hp = h; }
	void WriteParams(int32_t u, const VetMark& m) override { params[u] = m; }
	void Show(const VetLevelUp&) override { ++shows; }
};

bool SameMarks(const std::map<int32_t, VetMark>& a, const std::map<int32_t, VetMark>& b) {
	if (a.size() != b.size()) return false;
	for (auto i = a.begin(), j = b.begin(); i != a.end(); ++i, ++j)
		if (i->first != j->first || i->second.level != j->second.level || i->second.xp != j->second.xp
			|| i->second.prev != j->second.prev || i->second.next != j->second.next || i->second.regen != j->second.regen) return false;
	return true;
}
bool SameUnits(const std::map<int32_t, FakeUnit>& a, const std::map<int32_t, FakeUnit>& b) {
	if (a.size() != b.size()) return false;
	for (auto i = a.begin(), j = b.begin(); i != a.end(); ++i, ++j)
		if (i->first != j->first || i->second.hp != j->second.hp || i->second.maxHp != j->second.maxHp) return false;
	return true;
}

VetDefs Defs() {
	VetDefs d;
	d.units.resize(3);
	d.units[TANK] = {"T1-LAND-TANK-X", VetClass::T1, 1, -1, false, false, true, 100, 100};
	d.units[CMD] = {"HUM-CMD", VetClass::Command, 0, -1, true, false, true, 2000, 3000};
	d.units[TRANSPORT] = {"T1-AIR-TRANS-X", VetClass::T1, 1, -1, false, false, false, 300, 400};
	return d;
}

VetConfig Config() {
	VetConfig c;
	c.max_level = 3;
	c.health_step = 0.1f;
	c.heal_factor = 0.2f;
	c.factor_tier = {2.0f, 3.0f, -1, -1};
	c.regen_rows = {{"t1", {{1}, {2}, {3}}}, {"t2", {{10}, {20}}}, {"t3_and_command", {{5}}}};
	c.command_vet_mass = {{"default", {{100}, {200}}}};
	c.lost_share = "drop";
	return c;
}

struct Fixture {
	explicit Fixture(int32_t maxUnits = MAX_UNITS) : config(Config()), defs(Defs()), cx{config, nullptr, defs, 30} { state.Init(maxUnits); }
	void Add(int32_t id, int32_t def, int32_t team) {
		FakeUnit u;
		u.def = def; u.team = team; u.hp = u.maxHp = defs.units[def].health;
		world.units[id] = u;
	}
	void Hit(int32_t u, int32_t a, float damage) {
		VetDamage e;
		e.unit = u; e.team = world.units[u].team; e.attacker = a; e.attackerTeam = a != NONE ? world.units[a].team : NONE;
		e.damage = damage;
		VetUnitDamaged(state, e, world);
		world.units[u].hp -= damage;
	}
	void Kill(int32_t u, int32_t a, int32_t step) {
		VetDeath e;
		e.unit = u; e.unitDef = world.units[u].def; e.team = world.units[u].team;
		e.attacker = a; e.attackerTeam = a != NONE ? world.units[a].team : NONE;
		VetUnitDestroyed(state, cx, e, step, world);
		world.units.erase(u);
	}
	VetConfig config;
	VetDefs defs;
	VetContext cx;
	VetState state;
	FakeWorld world;
};

// steps 0 .. SAVED_AT; saved after the last, inside which cargo died before its transport
void Busy(Fixture& f) {
	f.Add(1, TANK, 0); f.Add(2, TANK, 0); f.Add(8, CMD, 0);
	f.Add(3, TANK, 2); f.Add(4, TANK, 2); f.Add(5, TANK, 2);
	f.Add(6, TRANSPORT, 2); f.Add(7, TANK, 2);
	f.world.units[6].cargo = {7};
	f.world.units[7].carrier = 6;
	for (int32_t step = 0; step <= SAVED_AT; ++step) {
		RunRegen(f.state, f.cx, f.world);
		if (step == 0) { f.Hit(3, 1, 30); f.Hit(3, 2, 20); f.Hit(4, 1, 50); f.Hit(4, 2, 10); f.Hit(1, 3, 40); }
		if (step == 1) SetCost(f.state, 4, 500);                                     // GG.Vet.SetCost (a fixture victim)
		if (step == 2) f.Kill(2, 5, step);                                           // its shares leave the lists, not the sums
		if (step == 3) Credit(f.state, f.cx, 1, 250, f.world);                       // level 1: regeneration, hp below max
		if (step == 4) Credit(f.state, f.cx, 8, 120, f.world);                       // a command unit's level
		if (step == 5) SetBase(f.state, f.cx, 8, 2900, f.world);                     // game_eco's SetBase
		if (step == 6) VetAllowTransfer(f.state, 5, true);                           // a capture under way
		if (step == 7) Carry(f.state, 9, true, 42, 1);                               // game_eco's capture: the new unit
		if (step == SAVED_AT) { f.Kill(7, NONE, step); f.world.units[6].cargo.clear(); }   // cargo dies before its transport (R1)
	}
}

void Step(Fixture& f, int32_t step) {
	RunRegen(f.state, f.cx, f.world);
	if (step == SAVED_AT + 1) f.Kill(6, 1, step);                                    // the transport, by an enemy
	if (step == SAVED_AT + 2) f.Kill(4, 1, step);                                    // 2's share dropped, 1's paid at 500 cost
	if (step == SAVED_AT + 3) { f.Hit(5, 1, 20); VetUnitGiven(f.state, f.cx, 5, f.world); }
	if (step == SAVED_AT + 4) f.Kill(3, 1, step);
	if (step == SAVED_AT + 5) f.Hit(1, 5, 15);
}

std::string Saved(const VetState& s) {
	Writer w;
	Save(s, w);
	return w.Bytes();
}

bool LoadBytes(Fixture& f, const std::string& bytes) {
	Reader r(bytes);
	return Load(f.state, r) && r.Ok() && r.AtEnd();
}

} // namespace

KT1_CASE("VETS-SAVE-ROUNDTRIP", "veterancy loaded into a used state writes the same bytes and runs on exactly as the unbroken one") {
	Fixture a;
	Busy(a);
	const std::string bytes = Saved(a.state);
	KT1_CHECK(Saved(a.state) == bytes);                                         // byte-stable
	KT1_CHECK(!a.state.regenerating.Empty());

	Fixture b;                                                                  // used: other units with damage and xp
	b.Add(20, TANK, 0); b.Add(21, TANK, 2);
	b.Hit(21, 20, 50);
	Credit(b.state, b.cx, 20, 500, b.world);
	KT1_CHECK(LoadBytes(b, bytes));
	KT1_CHECK(Saved(b.state) == bytes);
	KT1_CHECK(!b.state.units.index.Has(20) && !b.state.units.index.Has(21));   // nothing of b's own stays
	KT1_CHECK(!b.state.regenerating.Contains(20));

	b.world = a.world;                                                          // the engine's units as the save had them
	bool same = true;
	for (int32_t step = SAVED_AT + 1; step <= SAVED_AT + 40 && same; ++step) {
		Step(a, step);
		Step(b, step);
		same = Saved(a.state) == Saved(b.state) && SameMarks(a.world.params, b.world.params)
			&& SameUnits(a.world.units, b.world.units) && a.world.shows == b.world.shows;
		if (!same) testCase.Fail("the loaded veterancy parts from the unbroken one at step " + std::to_string(step));
	}
	KT1_CHECK(same);
	const auto s1 = a.state.units.index.SlotOf(1);
	KT1_CHECK(s1 >= 0 && a.state.level[s1] >= 2);                              // the kills after the load paid unit 1 a level
}

KT1_CASE("VETS-SAVE-RULE", "the rule's part comes back as saved; a ref without its Lua, or a stray fixture name, is refused") {
	VetRuleSave k;
	k.running = true; k.driven = true; k.handle = 1; k.carrier = 5; k.stored = 6; k.hasFixture = true; k.fixture = "SF-VET-1";
	Writer w;
	SaveRule(k, w);
	const std::string bytes = w.Bytes();
	VetRuleSave back;
	Reader r(bytes);
	KT1_CHECK(LoadRule(back, r) && r.AtEnd());
	KT1_CHECK(back.running && back.driven && back.handle == 1 && back.carrier == 5 && back.stored == 6 && back.hasFixture
		&& back.fixture == "SF-VET-1");
	k.handle = 0;
	Writer w2;
	SaveRule(k, w2);
	const std::string orphan = w2.Bytes();
	Reader r2(orphan);
	KT1_CHECK(!LoadRule(back, r2));
	const std::string cut = bytes.substr(0, bytes.size() - 1);
	Reader r3(cut);
	KT1_CHECK(!LoadRule(back, r3));
}

KT1_CASE("VETS-SAVE-REFUSE", "another unit limit, shares out of order, and every cut of the chunk, are refused") {
	Fixture a;
	Busy(a);
	const std::string bytes = Saved(a.state);
	Fixture fewer(MAX_UNITS / 2);
	KT1_CHECK(!LoadBytes(fewer, bytes));

	Fixture order;                                                              // one victim, two attackers: swap them
	order.Add(1, TANK, 0); order.Add(2, TANK, 0); order.Add(3, TANK, 2);
	order.Hit(3, 1, 10); order.Hit(3, 2, 20);
	const auto slot = order.state.units.index.SlotOf(3);
	std::swap(order.state.dealt[slot][0], order.state.dealt[slot][1]);
	const std::string swapped = Saved(order.state);
	Fixture fresh;
	KT1_CHECK(!LoadBytes(fresh, swapped));

	Fixture cut;
	int accepted = 0;
	for (size_t n = 0; n < bytes.size(); ++n)
		if (LoadBytes(cut, bytes.substr(0, n))) ++accepted;
	KT1_CHECK_EQ(accepted, 0);
	KT1_CHECK(LoadBytes(cut, bytes));                                           // the whole chunk still loads after them
	KT1_CHECK(Saved(cut.state) == bytes);
}
