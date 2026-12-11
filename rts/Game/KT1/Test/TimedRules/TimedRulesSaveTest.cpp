/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 TimedRules core cases (LUA-FREE H06 part 2): rows saved in a busy fight (stuns armed, re-armed and outlived by
// their unit, an end past the wheel's ring, a charge waiting on the economy) and loaded into a used state run on bit
// for bit as the unbroken rows do; another unit limit or row list, and every cut of the chunk, are refused.

#include "../KT1Test.h"

#include "Game/KT1/Core/TimedRules/TimedSave.h"

#include <cmath>
#include <map>
#include <string>
#include <utility>
#include <vector>

using namespace KT1::Core::TimedRules;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

namespace {

constexpr int32_t AREA = 1, SINGLE = 2, GATED = 3, CHARGED = 4;     // weapon defs (0: none)
constexpr int32_t TANK = 0, WALL = 1, CRUSHER = 2;                 // unit defs
constexpr int32_t ANYTHING = 0, GRADE1 = 1, RAMPART = 2;           // class ids
constexpr int32_t SPS = 30;
constexpr int32_t MAX_UNITS = 64;
constexpr int32_t SAVED_AT = 20;                                   // the busy steps 0 .. this - 1
constexpr int32_t FAR_DUE = 700;                                   // past the ring (512 steps): the overflow heap

struct FakeUnit {
	int32_t def = TANK, team = 0;
	float hp = 100, maxHp = 100;
	float pos[3] = {};
	float vel[3] = {};
	float radius = 10;
	bool dead = false, stunParam = false;
};

struct FakeWorld : TimedWorld {
	std::map<int32_t, FakeUnit> units;
	std::map<int32_t, float> paralyze;
	std::vector<std::pair<int32_t, int32_t>> destroyed;   // (unit, attacker)
	struct Req { int32_t team; float want; int32_t unit, weapon; };
	std::vector<Req> requests;
	int progress = 0, fired = 0;
	TimedState* state = nullptr;

	bool ValidUnit(int32_t u) override { return units.count(u) != 0; }
	bool DeadUnit(int32_t u) override { return units.count(u) && units[u].dead; }
	int32_t UnitTeam(int32_t u) override { return units.count(u) ? units[u].team : NONE; }
	int32_t UnitDef(int32_t u) override { return units.count(u) ? units[u].def : NONE; }
	bool Allied(int32_t a, int32_t b) override { return a == b; }
	bool Neutral(int32_t) override { return false; }
	bool Health(int32_t u, float& h, float& m) override { if (!units.count(u)) return false; h = units[u].hp; m = units[u].maxHp; return true; }
	bool Position(int32_t u, float (&p)[3]) override { if (!units.count(u)) return false; for (int i = 0; i < 3; ++i) p[i] = units[u].pos[i]; return true; }
	bool MidPosition(int32_t u, float (&p)[3]) override { return Position(u, p); }
	bool Velocity(int32_t u, float (&v)[3]) override { if (!units.count(u)) return false; for (int i = 0; i < 3; ++i) v[i] = units[u].vel[i]; return true; }
	float Radius(int32_t u) override { return units.count(u) ? units[u].radius : 0; }
	bool InAirLayer(int32_t) override { return false; }
	bool HasOrder(int32_t) override { return false; }
	void UnitsInSphere(const float (&p)[3], float r, std::vector<int32_t>& out) override {
		for (auto it = units.rbegin(); it != units.rend(); ++it) {   // descending: the core sorts
			const float dx = it->second.pos[0] - p[0], dy = it->second.pos[1] - p[1], dz = it->second.pos[2] - p[2];
			if (dx * dx + dy * dy + dz * dz <= r * r) out.push_back(it->first);
		}
	}
	void UnitsInCylinder(float x, float z, float r, std::vector<int32_t>& out) override {
		for (auto& [id, u] : units) { const float dx = u.pos[0] - x, dz = u.pos[2] - z; if (dx * dx + dz * dz <= r * r) out.push_back(id); }
	}
	void SetParalyze(int32_t u, float d) override { paralyze[u] = d; }
	void Destroy(int32_t u, int32_t a) override {
		destroyed.push_back({u, a});
		units.erase(u);
		if (state) TimedUnitDestroyed(*state, u);
	}
	void DamageUnit(int32_t, float, int32_t) override {}
	bool DamageActive() override { return true; }
	float ArmourMult(int32_t, const char*) override { return 1.0f; }
	bool StunParam(int32_t u) override { return units.count(u) && units[u].stunParam; }
	void WriteStunParam(int32_t u, bool on) override { if (units.count(u)) units[u].stunParam = on; }
	void RequestEnergy(int32_t team, float want, int32_t unit, int32_t weapon) override { requests.push_back({team, want, unit, weapon}); }
	void Show(const ChargeProgress&) override { ++progress; }
	void Show(const ChargeFired&) override { ++fired; }
};

StunEntry Entry(float seconds, float radius, std::vector<int32_t> allow, std::vector<int32_t> deny) {
	StunEntry e;
	e.seconds = seconds;
	e.steps = static_cast<int32_t>(std::floor(seconds * SPS + 0.5f));
	e.radius = radius;
	e.allow = std::move(allow);
	e.deny = std::move(deny);
	return e;
}

TimedDefs Defs() {
	TimedDefs d;
	d.classNames = {"anything", "grade_1", "rampart"};
	d.stuns.resize(5);
	d.stuns[AREA].entries = {Entry(2.0f, 24.0f, {GRADE1}, {RAMPART})};
	d.stuns[SINGLE].entries = {Entry(1.0f, 0.0f, {}, {})};
	d.stuns[GATED].entries = {Entry(2.5f, 24.0f, {ANYTHING}, {})};
	d.stuns[GATED].needsUpgrade = true;
	d.charges.resize(5);
	d.charges[CHARGED] = {30.0f, 15.0f};
	d.units.resize(3);
	d.units[TANK].classes = {GRADE1};
	d.units[TANK].weapons[0] = AREA;
	d.units[TANK].weapons[1] = CHARGED;
	d.units[WALL].classes = {GRADE1, RAMPART};
	d.units[WALL].crushable = true;
	d.units[CRUSHER].crusher = true;
	return d;
}

struct Fixture {
	explicit Fixture(int32_t maxUnits = MAX_UNITS, TimedRulesConfig cfg = {}) : config(std::move(cfg)), defs(Defs()),
		params(MakeTimedParams(config, SPS)), cx{defs, params} {
		state.Init(maxUnits, config);
		world.state = &state;
	}
	void Add(int32_t id, int32_t def, int32_t team, float x) {
		FakeUnit u;
		u.def = def; u.team = team; u.pos[0] = x;
		world.units[id] = u;
		TimedUnitCreated(state, cx, id, def);
	}
	void Kill(int32_t id) { world.units.erase(id); TimedUnitDestroyed(state, id); }
	TimedRulesConfig config;
	TimedDefs defs;
	TimedParams params;
	TimedContext cx;
	TimedState state;
	FakeWorld world;
};

void Explode(Fixture& f, int32_t weaponDef, int32_t at, int32_t attacker, int32_t step) {
	const float pos[3] = {f.world.units[at].pos[0], 0, 0};
	StunExplosion(f.state, f.cx, weaponDef, pos, attacker, step, f.world);
}

// one step as the rule runs it: the economy answers last step's requests, then the rows, the crushers and the charges
void Step(Fixture& f, int32_t step) {
	const std::vector<FakeWorld::Req> asked = std::move(f.world.requests);
	f.world.requests.clear();
	for (const FakeWorld::Req& q : asked) ChargeGrant(f.state, f.cx, q.unit, q.weapon, q.want, 0.75f);
	for (auto& [id, u] : f.world.units) u.pos[0] += u.vel[0];
	RunDue(f.state, f.cx, step, f.world);
	RunCrush(f.state, f.cx, step, f.world);
	RunCharges(f.state, f.cx, step, f.world);
	if (step % 7 == 0) ChargeFire(f.state, f.cx, 1, 2, step, f.world);
}

// steps 0 .. SAVED_AT - 1 of a small fight; saved after the last
void Busy(Fixture& f) {
	f.state.keepShots = true;                                    // Debug.KeepShots
	f.Add(1, TANK, 0, 0);                                        // the firer, with the charged gun
	f.Add(2, TANK, 2, 5);
	f.Add(3, WALL, 2, 200);                                      // crushable, far from the crusher yet
	f.Add(4, CRUSHER, 0, 100);
	f.world.units[4].vel[0] = 2;                                 // reaches the wall after the save
	f.Add(5, TANK, 2, 10);
	for (int32_t step = 0; step < SAVED_AT; ++step) {
		Step(f, step);
		if (step == 1) ChargeFire(f.state, f.cx, 1, 2, step, f.world);            // the first target: it charges
		if (step == 2) SetStunEnabled(f.state, 1, true, f.world);                 // the upgrade (R6)
		if (step == 3) Explode(f, SINGLE, 2, 1, step);                             // unit 2 to step 33
		if (step == 5) Explode(f, AREA, 2, 1, step);                               // 2 and 5 to 65: 2's end at 33 stays, stale
		if (step == 6) Explode(f, GATED, 2, 1, step);                              // to 81
		if (step == 8) f.Kill(5);                                                  // its ends stay on the wheel
		if (step == 9) Arm(f.state, RuleIndex(f.state, "crush"), 2, FAR_DUE);      // a row end past the ring
		if (step == 12) f.Add(5, TANK, 2, 300);                                    // the id again: the old ends skip it
		if (step == 15) ChargeSet(f.state, f.cx, 1, 2, 29.0f, f.world);           // GG.Charge.Set
	}
}

std::string Saved(const TimedState& s) {
	Writer w;
	Save(s, w);
	return w.Bytes();
}

bool LoadBytes(Fixture& f, const std::string& bytes) {
	Reader r(bytes);
	return Load(f.state, f.cx, r) && r.Ok() && r.AtEnd();
}

} // namespace

KT1_CASE("TMRS-SAVE-ROUNDTRIP", "rows loaded into a used state write the same bytes and run on exactly as the unbroken ones") {
	Fixture a;
	Busy(a);
	const std::string bytes = Saved(a.state);
	KT1_CHECK(Saved(a.state) == bytes);                                         // byte-stable
	KT1_CHECK(!a.state.stunLog.empty() && !a.world.requests.empty());

	Fixture b;                                                                  // used: other units, a stun, a log
	b.Add(9, TANK, 0, 0);
	b.Add(11, TANK, 2, 3);
	b.Add(12, CRUSHER, 2, 3);
	Explode(b, SINGLE, 11, 9, 0);
	ChargeFire(b.state, b.cx, 9, 2, 0, b.world);
	KT1_CHECK(LoadBytes(b, bytes));
	KT1_CHECK(Saved(b.state) == bytes);
	KT1_CHECK_EQ(DueStep(b.state, RuleIndex(b.state, "crush"), 2), FAR_DUE);
	KT1_CHECK_EQ(DueStep(b.state, RuleIndex(b.state, "stun"), 11), NONE);      // nothing of b's own stays

	b.world = a.world;                                                          // the engine's units, and the economy's open requests
	b.world.state = &b.state;
	bool same = true;
	for (int32_t step = SAVED_AT; step <= FAR_DUE + 2 && same; ++step) {
		Step(a, step);
		Step(b, step);
		same = Saved(a.state) == Saved(b.state) && a.world.paralyze == b.world.paralyze && a.world.destroyed == b.world.destroyed
			&& a.world.progress == b.world.progress && a.world.fired == b.world.fired && a.world.requests.size() == b.world.requests.size();
		if (!same) testCase.Fail("the loaded rows part from the unbroken ones at step " + std::to_string(step));
	}
	KT1_CHECK(same);
	// the run reached what the save held: the stuns ended, the crusher crushed, the charge fired, the far row ended
	KT1_CHECK_EQ(a.world.paralyze[2], 0.0f);
	KT1_CHECK(!a.world.destroyed.empty());
	KT1_CHECK(a.world.fired > 0 && !a.state.shotLog.empty());
	KT1_CHECK_EQ(DueStep(a.state, RuleIndex(a.state, "crush"), 2), NONE);
	KT1_CHECK_EQ(DueStep(b.state, RuleIndex(b.state, "crush"), 2), NONE);
}

KT1_CASE("TMRS-SAVE-HOOKS", "what the glue Lua handed once comes back as saved; a ref without its Lua is refused") {
	TimedHooks h;
	h.driven = true; h.handle = 1; h.energyRequest = 7; h.look = -2;
	Writer w;
	SaveHooks(h, w);
	const std::string bytes = w.Bytes();
	TimedHooks back;
	Reader r(bytes);
	KT1_CHECK(LoadHooks(back, r) && r.AtEnd());
	KT1_CHECK(back.driven && back.handle == 1 && back.energyRequest == 7 && back.look == -2);
	h.handle = 0;
	Writer w2;
	SaveHooks(h, w2);
	const std::string orphan = w2.Bytes();
	Reader r2(orphan);
	KT1_CHECK(!LoadHooks(back, r2));
	const std::string cut = bytes.substr(0, bytes.size() - 1);
	Reader r4(cut);
	KT1_CHECK(!LoadHooks(back, r4));
}

KT1_CASE("TMRS-SAVE-REFUSE", "another unit limit or row list, a weapon def this run does not charge, and every cut of the chunk, are refused") {
	Fixture a;
	Busy(a);
	const std::string bytes = Saved(a.state);
	Fixture fewer(MAX_UNITS / 2);
	KT1_CHECK(!LoadBytes(fewer, bytes));
	TimedRulesConfig rows;
	rows.rows.pop_back();
	Fixture other(MAX_UNITS, rows);
	KT1_CHECK(!LoadBytes(other, bytes));
	Fixture uncharged;
	uncharged.defs.charges[CHARGED].cost = 0;
	KT1_CHECK(!LoadBytes(uncharged, bytes));
	Fixture cut;
	int accepted = 0;
	for (size_t n = 0; n < bytes.size(); ++n) {
		const std::string part = bytes.substr(0, n);
		if (LoadBytes(cut, part)) ++accepted;
	}
	KT1_CHECK_EQ(accepted, 0);
	KT1_CHECK(LoadBytes(cut, bytes));                                           // the whole chunk still loads after them
	KT1_CHECK(Saved(cut.state) == bytes);
}
