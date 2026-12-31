/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps walk cases (S18), over a made-up world: the step's pauses and their order, build requests and grants,
// holds, feature and unit reclaim, capture, the Allow call-ins, and a recorded run replayed (docs/engine/
// LUA-FREE-REPLAY.md). With --traces each BuildSteps.kt1t runs as a case. Amounts are chosen to be exact in float.

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Game/KT1/Core/BuildSteps/BuildStepsSave.h"
#include "Game/KT1/Core/BuildSteps/Replay.h"
#include "Game/KT1/Core/BuildSteps/ReplayFields.h"
#include "Game/KT1/Core/Builders/AssistFocus.h"
#include "Game/KT1/Test/KT1Test.h"
#include "Game/KT1/Test/KT1TraceCase.h"

namespace {

using namespace KT1::Core::BuildSteps;
namespace Trace = KT1::Core::Trace;

constexpr int32_t BUILDER = 0;
constexpr int32_t SITE = 1;
constexpr int32_t VICTIM = 2;
constexpr int32_t HYDRO = 3;
constexpr int32_t CAPTURE_COMMAND = 130;

std::vector<DefFacts> Defs() {
	std::vector<DefFacts> d(4);
	d[BUILDER].builder = true;
	d[BUILDER].buildSpeed = 10;
	d[BUILDER].buildDistance = 100;
	d[SITE].buildTime = 100;
	d[SITE].metal = 200;
	d[SITE].energy = 400;
	d[SITE].capturable = true;
	d[SITE].reclaimable = true;
	d[VICTIM] = d[SITE];
	d[VICTIM].needsPoint = true;
	d[VICTIM].xsize = 2;
	d[VICTIM].zsize = 2;
	d[HYDRO] = d[SITE];
	d[HYDRO].needsHydrocarbon = true;
	d[HYDRO].xsize = 3;
	d[HYDRO].zsize = 3;
	return d;
}

Values Active() {
	Values v;
	v.settleSteps = 3;
	v.stepsPerSecond = 30;
	v.settlesPerSecond = 10;
	v.startHealth = 4;
	v.reclaimFactor = 4;
	v.captureFactor = 2;
	v.repairFactor = 0.5f;
	v.unitReclaimFactor = 10;
	v.captureGrace = 90;
	v.exitWait = 30;
	v.padFree = 0.5f;
	v.cell = 16;
	return v;
}

// a world of a few units and features; `changed` hears the changes a write raises, as the Lua call-ins would
struct Small: World {
	std::map<int32_t, UnitFacts> units;
	ShieldWork shield;
	ShieldWork ShieldOf(UnitId id) override { return id == 2 ? shield : ShieldWork{}; }
	void RepairShield(UnitId id, float amount) override { if (id == 2) shield.room -= amount; }
	FuelWork tank;      // unit 2's
	FuelWork FuelOf(UnitId id) override { return id == 2 ? tank : FuelWork{}; }
	bool upgrading = false;   // unit 2 upgrades, with everybody's help
	bool HelpsUpgrade(UnitId, UnitId id) override { return id == 2 && upgrading; }
	void Refuel(UnitId id, float seconds) override { if (id == 2) tank.room = std::max(0.0f, tank.room - seconds); }
	std::map<int32_t, FeatureFacts> features;
	std::map<int32_t, int32_t> building;
	std::map<int32_t, Guards> guards;
	std::map<int32_t, Place> places;
	Amounts factors{1, 1};
	std::map<int32_t, CommandFacts> orders;
	std::vector<float> asked;                  // tag, metal, energy per request
	std::map<int32_t, float> askedBy;          // energy asked, by army
	std::vector<std::string> done;
	Amounts gained;
	std::function<void(const Input&)> changed;
	std::vector<Noted> notes;
	bool mayCreate = true;
	std::vector<std::pair<UnitId, UnitId>> ended;
	bool allies = false;
	bool paused = false;
	UnitId pausedUnit = NONE;
	bool deferDeletion = false;
	Amounts stored;
	CaptureCargo cargo;
	std::map<UnitId, float> shown;

	void Add(int32_t id, int32_t def, int32_t team, float progress, float health) {
		units[id] = {true, false, progress < 1, def, team, 0, health, 100, progress};
	}
	UnitFacts Unit(UnitId id) override { return units.count(id) ? units[id] : UnitFacts{}; }
	Place Where(UnitId id) override { return places.count(id) ? places[id] : Place{}; }
	UnitId Building(UnitId id) override { return building.count(id) ? building[id] : NONE; }
	bool Paused(UnitId id) override { return paused || id == pausedUnit; }
	bool Queued(UnitId) override { return false; }
	bool HasOrders(UnitId) override { return true; }
	Guards GuardsOf(UnitId id) override { return guards[id]; }
	Amounts BuildFactors(UnitId) override { return factors; }
	CommandFacts Order(UnitId id) override { return orders[id]; }
	FeatureFacts Feature(int32_t id) override { return features.count(id) ? features[id] : FeatureFacts{}; }
	Amounts Stored(int32_t) override { return stored; }
	Amounts Storage(int32_t) override { return {1000, 1000}; }
	float TeamValue(int32_t, Param) override { return 0; }
	void Near(const KT1::Core::Placement::Rect&, std::vector<NearUnit>&) override {}
	void SetHealth(UnitId id, float h) override { units[id].health = h; }
	void SetBuild(UnitId id, float h, float p) override {
		units[id].health = h;
		units[id].progress = p;
		units[id].beingBuilt = p < 1;
		if (p >= 1) {
			Input in;
			in.op = Op::Finished;
			in.unit = id;
			changed(in);
		}
	}
	void SetMaxHealth(UnitId id, float h) override { units[id].maxHealth = h; }
	void SetCapture(UnitId id, float progress) override { shown[id] = progress; }
	bool MayCreate(int32_t, int32_t) override { return mayCreate; }
	bool Allied(int32_t team, int32_t other) override { return allies || team == other; }
	CaptureCargo CargoOf(UnitId) override { return cargo; }
	HeldCargo held;
	HeldCargo HoldCargo(UnitId id, int32_t team) override {
		done.push_back("hold " + std::to_string(id) + " " + std::to_string(team));
		return held;
	}
	void BoardCargo(UnitId id, const HeldCargo& h) override {
		done.push_back("board " + std::to_string(id) + " " + std::to_string(h.aboard.size()) + " " + std::to_string(h.stored.size()));
	}
	int cueCount = 0;
	void ReclaimCue(UnitId, int32_t, bool) override { ++cueCount; }
	void DestroyReclaimed(UnitId id) override { done.push_back("reclaimed " + std::to_string(id)); Destroy(id); }
	void Destroy(UnitId id) override {
		done.push_back("destroy " + std::to_string(id));
		units.erase(id);
		Input in;
		in.op = Op::Destroyed;
		in.unit = id;
		changed(in);
	}
	UnitId Create(int32_t def, const Place&, int32_t, int32_t team) override {
		Add(7, def, team, 1, 100);
		done.push_back("create 7");
		return 7;
	}
	void DestroyFeature(int32_t id) override { if (!deferDeletion) features.erase(id); }
	void SetFeature(int32_t id, Amounts left, float, Amounts) override { features[id].left = left; }
	void Request(int32_t army, Amounts a, UnitId, uint32_t tag) override {
		askedBy[army] += a.e;
		asked.insert(asked.end(), {static_cast<float>(tag), a.m, a.e});
	}
	void Gain(int32_t, Amounts a) override { gained = {gained.m + a.m, gained.e + a.e}; }
	void EndCapture(UnitId c, UnitId t) override { ended.push_back({c, t}); }
	void ReclaimOrder(UnitId b, int32_t f) override { done.push_back("order " + std::to_string(b) + " " + std::to_string(f)); }
	void UnitValue(UnitId id, Param p, float v) override {
		done.push_back("param " + std::to_string(id) + " " + std::to_string(static_cast<int>(p)) + " "
			+ std::to_string(static_cast<int>(v)));
	}
	void SetTeamValue(int32_t, Param, float, bool) override {}
	void Rolled(const RollLine&) override {}
	void Note(Column c, int32_t id, int32_t index, float v) override { notes.push_back({c, id, index, v}); }
	bool Did(const std::string& what) const {
		for (const std::string& d : done)
			if (d == what) return true;
		return false;
	}
};

Input Change(Op op, int32_t unit, int32_t other = NONE, int32_t def = NONE) {
	Input in;
	in.op = op;
	in.unit = unit;
	in.other = other;
	in.def = def;
	return in;
}

// a builder (unit 1) on a half-built site (unit 2); `to` is the World the walk is given
struct Run {
	Small world;
	Walk walk;
	World* to = &world;
	std::vector<Await> pauses;

	Run() {
		walk.Init(16, 2, Active(), Defs(), {CAPTURE_COMMAND});
		world.changed = [this](const Input& in) { walk.Apply(in); };
		world.Add(1, BUILDER, 0, 1, 100);
		world.Add(2, SITE, 0, 0.5f, 50);
		walk.Apply(Change(Op::Existing, 1, NONE, BUILDER));
	}
	void Step(int32_t now, const std::function<void(const Pending&)>& answer = {}) {
		Pending p;
		while (walk.Step(now, *to, p)) {
			pauses.push_back(p.kind);
			if (answer) answer(p);
		}
	}
};

} // namespace

KT1_CASE("ECOB-REBUILD-HEALTH", "09-013 starting a fresh site leaves an engineer's rebuild health intact without granting progress") {
	Run r;
	r.world.Add(2, SITE, 0, 0, 45);
	r.world.Add(3, SITE, 0, 0, 0.1f);
	Input rebuilt = Change(Op::Created, 2, 1, SITE);
	rebuilt.on = true;
	r.walk.Apply(rebuilt);
	r.walk.Apply(Change(Op::Created, 3, 1, SITE));
	r.Step(0);
	KT1_CHECK(r.world.units[2].health == 45 && r.world.units[2].progress == 0);
	KT1_CHECK(r.world.units[3].health == Active().startHealth && r.world.units[3].progress == 0);
}

KT1_CASE("ECOB-GUARD-FOCUS", "only the active guard may contribute work, including behind an internal follow move") {
	using KT1::Core::Builders::ActiveGuard;
	enum { MOVE, GUARD, WAIT, REPAIR };
	struct Order {
		int cmd;
		int target = NONE;
		bool internal = false;
		int GetID() const { return cmd; }
		bool IsInternalOrder() const { return internal; }
		int GetNumParams() const { return target == NONE ? 0 : 1; }
		int GetParam(int) const { return target; }
	};
	const auto focus = [](std::vector<Order> queue) { return ActiveGuard(queue, GUARDS, GUARD, MOVE); };
	KT1_CHECK(focus({{GUARD, 2}, {GUARD, 3}}) == 2);
	KT1_CHECK(focus({{MOVE, NONE, true}, {GUARD, 3}}) == 3);
	KT1_CHECK(focus({{MOVE}, {GUARD, 3}}) == NONE);
	KT1_CHECK(focus({{WAIT}, {GUARD, 3}}) == NONE);
	KT1_CHECK(focus({{REPAIR, 2, true}, {GUARD, 3}}) == NONE);
	const auto helps = [](std::vector<Order> queue, bool assigned) {
		return KT1::Core::Builders::AssistsUpgrade(queue, 3, assigned, GUARD, MOVE, REPAIR);
	};
	KT1_CHECK(helps({{MOVE, NONE, true}, {GUARD, 3}}, false));
	KT1_CHECK(helps({{REPAIR, 3, true}, {GUARD, 3}}, false));    // PARITY:faf-re CUnitRepairTask.cpp:417-433
	KT1_CHECK(!helps({{REPAIR, 2, true}, {GUARD, 3}}, false));   // it mends another first
	KT1_CHECK(!helps({{REPAIR, 3}, {GUARD, 3}}, false));         // a player's repair mends the hull
	KT1_CHECK(!helps({{REPAIR, 3, true}, {GUARD, 2}}, false));
	KT1_CHECK(!helps({{REPAIR, 3, true}}, false));
	KT1_CHECK(!helps({{WAIT}, {GUARD, 3}}, false));
	KT1_CHECK(!helps({{GUARD, 2}, {GUARD, 3}}, false));
	KT1_CHECK(!helps({}, false));
	KT1_CHECK(helps({}, true));                       // host is healthy, repair order already consumed
	KT1_CHECK(helps({{REPAIR, 3}}, true));
	KT1_CHECK(!helps({{REPAIR, 2}}, true));
	KT1_CHECK(!helps({{MOVE}}, true));                // player picked new work before the next drone scan
	// a player's repair of an installing commander: PARITY:faf-re CBuildTaskHelper.cpp:314-337
	const auto installs = [](std::vector<Order> queue, int building) {
		return KT1::Core::Builders::RepairsInstall(queue, 3, building, REPAIR);
	};
	KT1_CHECK(installs({{REPAIR, 3}}, 3) && installs({{REPAIR, 3}, {MOVE}}, 3));
	KT1_CHECK(installs({{REPAIR, 3, true}, {GUARD, 3}}, 3));
	KT1_CHECK(!installs({{REPAIR, 3}}, NONE));        // still on its way
	KT1_CHECK(!installs({{REPAIR, 2}}, 2));
	KT1_CHECK(!installs({{WAIT}, {REPAIR, 3}}, 3) && !installs({{MOVE}, {REPAIR, 3}}, 3) && !installs({}, 3));
}

KT1_RATE_CASE("ECOB-COMMAND-SETUP", "ORD-006 v4 R2: command latency resets on a new job and leaves existing shortcuts intact") {
	const int sps = testCase.StepsPerSecond();
	const int step = sps / 10;   // ten economy settles per second
	const auto setup = [=](Run& r, bool builder = true, bool turn = true) {
		auto defs = Defs();
		defs[BUILDER].command = true;
		defs[BUILDER].builder = builder;
		defs[BUILDER].hasArm = true;   // REQ ORD-006 v4 R2: armUnfold defaults to zero
		defs[VICTIM].factory = true;
		auto v = Active();
		v.stepsPerSecond = sps;
		v.settleSteps = step;
		v.armTurn = turn ? 6.2831853f : 0.0f;   // PARITY:G0-ORD, a full turn per second
		v.workLatency = 2 * step;   // PARITY:T0-LAND-CMD-A
		v.reclaimLatency = 9 * step;   // PARITY:G0-ECO legacy wait must not apply
		r.walk.Init(16, 2, v, defs, {CAPTURE_COMMAND});
		r.walk.Apply(Change(Op::Existing, 1, NONE, BUILDER));
	};
	// Small supplies no direction. An open arm is ready, then the work latency applies once.
	Run site;
	setup(site);
	site.world.Add(3, SITE, 0, 0.5f, 50);
	for (int tick = 1; tick <= 8; ++tick) {
		site.world.building[1] = tick <= 4 ? 2 : 3;
		site.world.asked.clear();
		site.Step(tick * step);
		const bool ready = tick == 3 || tick == 4 || tick == 7 || tick == 8;
		KT1_CHECK_EQ(!site.world.asked.empty(), ready);
		if (ready) site.walk.Grant(0, 1, tick * step, site.world);
	}
	Run unit;
	setup(unit);
	unit.world.Add(3, SITE, 1, 0.5f, 50);
	unit.world.orders[1] = {true, true, false, 1, 3.0f};
	for (int tick = 1; tick <= 3; ++tick) {
		unit.walk.Apply(Change(Op::ReclaimStep, 1, 3));
		unit.Step(tick * step);
		KT1_CHECK_EQ(unit.world.units[3].progress < 0.5f, tick == 3);
	}
	Run capture;
	setup(capture);
	capture.world.Add(3, SITE, 1, 1, 60);
	capture.walk.Apply(Change(Op::CaptureStep, 1, 3));
	capture.Step(step);
	KT1_CHECK(!capture.world.asked.empty());
	Run assistant;
	setup(assistant);
	assistant.world.Add(3, VICTIM, 0, 1, 100);
	assistant.world.building[3] = 2;
	assistant.world.guards[1] = {1, {3}};
	assistant.Step(step);
	KT1_CHECK(!assistant.world.asked.empty());
	Run disabled;
	setup(disabled, true, false);
	disabled.world.building[1] = 2;
	disabled.Step(step);
	KT1_CHECK(!disabled.world.asked.empty());
	Run scripted;
	setup(scripted, false);
	scripted.world.building[1] = 2;
	scripted.Step(step);
	KT1_CHECK(scripted.world.asked.empty());
	Input speed = Change(Op::BuildSpeed, 1);
	speed.value = 10;
	scripted.walk.Apply(speed);
	scripted.Step(2 * step);
	KT1_CHECK(!scripted.world.asked.empty());
}

KT1_CASE("ECOB-LIVE-RATE", "construction and repair follow the current build speed including zero") {
	Run r;
	r.world.building[1] = 2;
	Input speed = Change(Op::BuildSpeed, 1);
	speed.value = 5;
	r.walk.Apply(speed);
	r.Step(0);
	KT1_CHECK(r.world.asked == std::vector<float>({0, 1, 2}));
	r.walk.Grant(0, 1, 0, r.world);
	KT1_CHECK(std::fabs(r.world.units[2].progress - 0.505f) < 1e-6f);
	r.world.asked.clear();
	speed.value = 0;
	r.walk.Apply(speed);
	r.Step(3);
	KT1_CHECK(r.world.asked.empty());
	r.world.Add(2, SITE, 0, 1, 50);
	r.Step(6);
	KT1_CHECK(r.world.asked.empty());
	speed.value = 20;
	r.walk.Apply(speed);
	r.Step(9);
	KT1_CHECK(r.world.asked == std::vector<float>({0, 2, 4}));
	r.walk.Grant(0, 1, 9, r.world);
	KT1_CHECK_EQ(r.world.units[2].health, 52.0f);
}

KT1_CASE("ECOB-FACTORY-ALLIANCE", "a guard stops assisting when the factory changes to an enemy") {
	Run r;
	auto defs = Defs();
	defs[VICTIM].factory = true;
	r.walk.Init(16, 2, Active(), defs, {CAPTURE_COMMAND});
	r.walk.Apply(Change(Op::Existing, 1, NONE, BUILDER));
	r.world.Add(3, VICTIM, 1, 1, 100);
	r.world.building[3] = 2;
	r.world.guards[1] = {1, {3}};
	r.world.allies = true;
	r.Step(0);
	KT1_CHECK(r.world.asked.size() == 3);
	r.walk.Grant(0, 1, 0, r.world);
	r.world.allies = false;
	r.world.asked.clear();
	r.Step(3);
	KT1_CHECK(r.world.asked.empty());
}

// PARITY:faf-re CUnitRepairTask.cpp BuildRangeGap: planar distance less the builder's footprint and the factory's skirt
KT1_CASE("ECOB-FACTORY-REACH", "a guard helps its factory from its build distance plus both bodies' sides, not one square further") {
	const auto helps = [](float x) {
		Run r;
		auto defs = Defs();
		defs[BUILDER].side = 8;
		defs[BUILDER].xsize = defs[BUILDER].zsize = 2;   // the engine's doubled size does not count
		defs[VICTIM].factory = true;
		defs[VICTIM].side = 40;
		r.walk.Init(16, 2, Active(), defs, {CAPTURE_COMMAND});
		r.walk.Apply(Change(Op::Existing, 1, NONE, BUILDER));
		r.world.Add(3, VICTIM, 0, 1, 100);
		r.world.building[3] = 2;
		r.world.guards[1] = {1, {3}};
		r.world.places[1].x = x;
		r.Step(0);
		return r.world.asked.size() == 3;
	};
	KT1_CHECK(helps(148));
	KT1_CHECK(!helps(149));
	KT1_CHECK(!helps(156));
}

KT1_CASE("ECOB-FACTORY-PAUSE", "DS-000164: a paused factory's assistant builds on and pays its own share; each obeys its own pause") {
	Run r;
	auto defs = Defs();
	defs[VICTIM].factory = true;
	r.walk.Init(16, 2, Active(), defs, {CAPTURE_COMMAND});
	r.walk.Apply(Change(Op::Existing, 1, NONE, BUILDER));
	r.world.Add(3, VICTIM, 0, 1, 100);
	r.world.building[3] = 2;
	r.world.guards[1] = {1, {3}};
	r.world.pausedUnit = 3;                    // the factory: the assistant works on
	const float before = r.world.units[2].progress;
	r.Step(0);
	KT1_CHECK(r.world.asked.size() == 3 && r.world.asked[1] > 0);
	r.walk.Grant(0, 1, 0, r.world);
	KT1_CHECK(r.world.units[2].progress > before);
	r.world.asked.clear();
	r.world.pausedUnit = 1;                    // the assistant itself: it stops
	r.Step(3);
	KT1_CHECK(r.world.asked.empty());
	r.world.pausedUnit = NONE;
	r.Step(6);
	KT1_CHECK(r.world.asked.size() == 3);
}

KT1_CASE("ECO-012-U", "a factory paused over a unit just begun makes no progress for 3 s, and goes on in the first settle after the pause") {
	Run r;
	auto defs = Defs();
	defs[BUILDER].factory = true;              // 10 of 100 build seconds a second: 0.01 a settle, 2 mass and 4 energy
	r.walk.Init(16, 2, Active(), defs, {CAPTURE_COMMAND});
	r.walk.Apply(Change(Op::Existing, 1, NONE, BUILDER));
	r.world.Add(2, SITE, 0, 0, 4);
	r.world.building[1] = 2;
	r.world.pausedUnit = 1;
	constexpr int PAUSE = 90;                  // 3 s at 30 steps a second
	for (int now = 0; now < PAUSE; ++now) r.Step(now);
	KT1_CHECK(r.world.asked.empty());
	KT1_CHECK_EQ(r.world.units[2].progress, 0.0f);
	KT1_CHECK(r.walk.HoldOf(1) == PAUSED);
	r.world.pausedUnit = NONE;
	r.Step(PAUSE);
	KT1_CHECK(r.world.asked == std::vector<float>({0, 2, 4}));
	r.walk.Grant(0, 1, PAUSE, r.world);
	KT1_CHECK_EQ(r.world.units[2].progress, 0.01f);
	KT1_CHECK(r.walk.HoldOf(1) == FREE);
}

KT1_CASE("ECOB-GUARD-REPAIR-FOCUS", "a guard repairs its damaged factory before resuming work on the factory's product") {
	Run r;
	auto defs = Defs();
	defs[VICTIM].factory = true;
	r.walk.Init(16, 2, Active(), defs, {CAPTURE_COMMAND});
	r.walk.Apply(Change(Op::Existing, 1, NONE, BUILDER));
	r.world.Add(3, VICTIM, 0, 1, 99);
	r.world.building[1] = 3;
	r.world.building[3] = 2;
	Input facts = Change(Op::Facts, NONE);
	facts.facts.guardRepair = {1};
	r.walk.Apply(facts);
	r.Step(0);
	r.walk.Grant(0, 1, 0, r.world);
	KT1_CHECK(r.world.units[3].health == 100 && r.world.units[2].progress == 0.5f);
	r.world.guards[1] = {1, {3}};
	r.Step(3);
	r.walk.Grant(0, 1, 3, r.world);
	KT1_CHECK(r.world.units[2].progress > 0.5f);
}

KT1_CASE("ECOB-BUILD-DISCOUNT", "refundable spending uses the same adjacency at request time as the actual charge") {
	Run r;
	r.world.units[2].progress = 0;
	r.world.building[1] = 2;
	r.world.factors = {0.5f, 0.25f};
	r.Step(0);
	KT1_CHECK(r.world.asked == std::vector<float>({0, 1, 1}));
	r.world.factors = {1, 1};
	r.walk.Grant(0, 0.5f, 0, r.world);
	Amounts paid;
	KT1_CHECK(r.walk.PaidOf(2, paid) && paid.m == 0.5f && paid.e == 0.5f);
	r.Step(3);
	r.walk.Grant(0, 1, 3, r.world);
	KT1_CHECK(r.walk.PaidOf(2, paid) && paid.m == 2.5f && paid.e == 4.5f);
}

KT1_CASE("ECOB-SHIELD-REPAIR", "08-027/039: share work between hull and shield, honor funding and cap simultaneous requests") {
	Run r;
	r.world.Add(2, SITE, 0, 1, 50);
	r.world.building[1] = 2;
	r.world.shield = {10, 2};
	r.Step(0);
	KT1_CHECK(r.world.asked.size() == 3 && std::fabs(r.world.asked[1] - 1) < 1e-4f);
	r.walk.Grant(0, 0.5f, 0, r.world);
	KT1_CHECK(r.world.units[2].health == 50.25f && r.world.shield.room == 9.5f);
	r.world.units[2].health = 100;
	r.world.shield.room = 3;
	for (const int id: {3, 4}) {
		r.world.Add(id, BUILDER, 0, 1, 100);
		r.walk.Apply(Change(Op::Existing, id, NONE, BUILDER));
		r.world.building[id] = 2;
	}
	r.world.asked.clear();
	r.Step(3);
	KT1_CHECK(r.world.asked.size() == 6);
	KT1_CHECK(std::fabs(r.world.asked[1] + r.world.asked[4] - 1.5f) < 1e-4f);
	KT1_CHECK(r.walk.PendingShield(2) == 3);
	r.walk.Grant(0, 1, 3, r.world);
	r.walk.Grant(1, 1, 3, r.world);
	KT1_CHECK(r.world.units[2].health == 100 && r.world.shield.room == 0);
}

KT1_CASE("ECOB-REFUEL", "DS-000167: a repair fills a landed aircraft's tank at the tank's own speed and the full repair cost") {
	Run r;
	r.world.Add(2, SITE, 0, 1, 100);
	r.world.building[1] = 2;
	const auto near = [](float a, float b) { return std::fabs(a - b) < 1e-4f; };
	r.Step(0);
	KT1_CHECK(r.world.asked.empty());                    // whole, and no tank: nothing to do
	r.world.tank = {50, 20};                             // 50 s missing, 20 s of fuel a second
	r.Step(3);
	KT1_CHECK(r.world.asked.size() == 3 && near(r.world.asked[1], 1) && near(r.world.asked[2], 2));
	r.walk.Grant(0, 0, 3, r.world);
	KT1_CHECK(near(r.world.tank.room, 50));              // unpaid: none
	r.walk.Grant(0, 0.5f, 3, r.world);
	KT1_CHECK(near(r.world.tank.room, 48));              // a shortage does not slow it
	r.world.units[2].health = 50;
	r.world.asked.clear();
	r.Step(6);
	KT1_CHECK(r.world.asked.size() == 3 && near(r.world.asked[1], 1) && near(r.world.asked[2], 2));
	r.walk.Grant(0, 1, 6, r.world);
	KT1_CHECK(near(r.world.tank.room, 47) && near(r.world.units[2].health, 50.5f));   // damaged: both at half
	r.world.units[2].health = 100;
	r.world.tank.room = 1;
	r.Step(9);
	r.walk.Grant(0, 1, 9, r.world);
	KT1_CHECK(r.world.tank.room == 0);
	r.world.asked.clear();
	r.Step(12);
	KT1_CHECK(r.world.asked.empty());                    // full: the work is over
}

KT1_CASE("ECOB-ONE-RATE", "a builder whose rate goes into its target's upgrade mends nothing until that is over") {
	// PARITY:faf-re CBuildTaskHelper.cpp:314-337, CUnitRepairTask.cpp:417-433
	Run r;
	r.world.Add(2, SITE, 0, 1, 50);
	r.world.building[1] = 2;
	r.world.upgrading = true;
	r.Step(0);
	KT1_CHECK(r.world.asked.empty() && r.world.units[2].health == 50);
	r.world.upgrading = false;
	r.Step(3);
	KT1_CHECK(r.world.asked.size() == 3);
	r.walk.Grant(0, 1, 3, r.world);
	KT1_CHECK(r.world.units[2].health > 50);
}

KT1_CASE("ECOB-ONE-RATE-SHIELD", "a guard whose rate goes into its charge's install tops up no shield with it") {
	// PARITY:faf-re CBuildTaskHelper.cpp:314-337
	using KT1::Core::Builders::ShieldGuard;
	using KT1::Core::Builders::TopsUpShield;
	const ShieldGuard idle{true};
	KT1_CHECK(TopsUpShield(idle));
	ShieldGuard g = idle;
	g.helpsInstall = true;
	KT1_CHECK(!TopsUpShield(g));
	g.helpsInstall = false;      // the install is over
	KT1_CHECK(TopsUpShield(g));
	g.upgrading = true;
	KT1_CHECK(!TopsUpShield(g));
	KT1_CHECK(!TopsUpShield({}));
	KT1_CHECK(!TopsUpShield({true, true}) && !TopsUpShield({true, false, true}));
}

KT1_CASE("ECOB-REFUEL-AIRBORNE", "DS-000167: an aircraft in the air takes no fuel from a repair; a fixed-time army fills the tank at once") {
	Run r;
	r.world.Add(2, SITE, 0, 1, 100);
	r.world.building[1] = 2;
	r.world.tank = {50, 20};
	r.world.units[2].airborne = true;
	r.Step(0);
	KT1_CHECK(r.world.asked.empty() && r.world.tank.room == 50);
	r.world.units[2].airborne = false;
	r.Step(3);
	KT1_CHECK(r.world.asked.size() == 3);
	r.world.units[2].airborne = true;                    // it took off before the grant
	r.walk.Grant(0, 1, 3, r.world);
	KT1_CHECK(r.world.tank.room == 50);
	r.world.units[2].airborne = false;
	Input facts = Change(Op::Facts, NONE);
	facts.facts.fixed.emplace_back(0, 1.0f);
	r.walk.Apply(facts);
	r.Step(6);
	KT1_CHECK(r.world.tank.room == 0);
}

KT1_CASE("ECOB-ASSIST-REMAINDER", "several builders share only the remaining build or repair cost, including after shortage") {
	for (const bool repair : {false, true}) {
		Run r;
		r.world.units[2].progress = repair ? 1.0f : 0.984375f;
		r.world.units[2].beingBuilt = !repair;
		r.world.units[2].health = 98.5f;
		for (const int id : {1, 3, 4}) {
			r.world.Add(id, BUILDER, 0, 1, 100);
			r.walk.Apply(Change(Op::Existing, id, NONE, BUILDER));
			r.world.building[id] = 2;
		}
		r.Step(0);
		KT1_CHECK(r.world.asked.size() == 6);
		const float cost = repair ? 1.5f : 3.125f;
		KT1_CHECK(std::fabs(r.world.asked[1] + r.world.asked[4] - cost) < 1e-4f);
		r.walk.Grant(0, 0.5f, 0, r.world);
		r.walk.Grant(1, 0.5f, 0, r.world);
		r.world.asked.clear();
		r.Step(3);
		KT1_CHECK(r.world.asked.size() == 3 && std::fabs(r.world.asked[1] - cost * 0.5f) < 1e-4f);
		r.walk.Grant(0, 1, 3, r.world);
		KT1_CHECK(r.world.units[2].progress == 1 && (!repair || r.world.units[2].health == 100));
	}
}

KT1_CASE("ECOB-REPAIR-ALLY", "a stale focus cannot build or repair an enemy after an alliance change") {
	for (const float progress : {0.5f, 1.0f}) {
		Run r;
		r.world.Add(2, SITE, 1, progress, 50);
		r.world.building[1] = 2;
		r.Step(0);
		KT1_CHECK(r.world.asked.empty());
		r.world.allies = true;
		r.Step(3);
		KT1_CHECK_EQ(r.world.asked.size(), size_t(3));
		r.world.asked.clear();
		r.world.allies = false;
		r.Step(6);
		KT1_CHECK(r.world.asked.empty());
	}
}

KT1_CASE("ECOB-STATION-REPAIR", "station and engineer pay only for missing health at the repair factor") {
	Run r;
	r.world.Add(2, SITE, 0, 1, 99);
	r.world.Add(3, BUILDER, 0, 1, 100);
	r.walk.Apply(Change(Op::Existing, 3, NONE, BUILDER));
	r.world.building[3] = 2;
	Input station = Change(Op::StationWork, 1, 2);
	station.value = 0.5f;
	r.walk.Apply(station);
	r.Step(0);
	// One of two drones contributes half a point, leaving the engineer the other half.
	KT1_CHECK(r.world.asked == std::vector<float>({0, 0.5f, 1, 1, 0.5f, 1}));
	r.walk.Grant(0, 1, 0, r.world);
	KT1_CHECK_EQ(r.world.units[2].health, 99.5f);
	r.walk.Grant(1, 1, 0, r.world);
	KT1_CHECK_EQ(r.world.units[2].health, 100.0f);
}

KT1_CASE("ECOB-STATION-BUILD", "station work counts for refunds and expires after one settle") {
	Run r;
	Input station = Change(Op::StationWork, 1, 2);
	station.value = 0.5f;
	r.walk.Apply(station);
	r.Step(0);
	KT1_CHECK(r.world.asked == std::vector<float>({0, 1, 2}));
	r.walk.Grant(0, 1, 0, r.world);
	Amounts paid;
	KT1_CHECK(r.walk.PaidOf(2, paid) && paid.m == 101 && paid.e == 202);
	r.world.asked.clear();
	r.Step(3);
	KT1_CHECK(r.world.asked.empty());
}

KT1_CASE("ECOB-STATION-YARD", "a static station assists an independent site at its own rate without claiming factory ownership") {
	Run r;
	auto defs = Defs();
	defs[BUILDER].factory = true;   // a static builder with a yard map
	defs[BUILDER].buildSpeed = 15;
	defs[SITE].buildTime = 150;
	r.walk.Init(16, 2, Active(), defs, {CAPTURE_COMMAND});
	r.walk.Apply(Change(Op::Created, 1, NONE, BUILDER));
	r.walk.Apply(Change(Op::Finished, 1));
	r.walk.Apply(Change(Op::Created, 2, NONE, SITE));
	Input station = Change(Op::StationWork, 1, 2);
	station.value = 1;
	for (int tick = 1; tick <= 30; ++tick) {
		const int now = tick * Active().settleSteps;
		r.walk.Apply(station);
		r.Step(now);
		KT1_CHECK(r.walk.BuiltBy(2) == NONE);
		r.walk.Grant(0, 1, now, r.world);
	}
	KT1_CHECK(std::fabs(r.world.units[2].progress - 0.8f) < 1e-5f);
}

KT1_CASE("ECOB-STATION-DISCOUNT", "a station with no build menu pays its own adjacency rates for assistance") {
	Run r;
	r.world.factors = {0.5f, 0.75f};
	Input station = Change(Op::StationWork, 1, 2);
	station.value = 1;
	r.walk.Apply(station);
	r.Step(0);
	KT1_CHECK(r.world.asked == std::vector<float>({0, 1, 3}));
	r.walk.Grant(0, 1, 0, r.world);
	Amounts paid;
	KT1_CHECK(r.walk.PaidOf(2, paid) && paid.m == 101 && paid.e == 203);
}

KT1_CASE("ECOB-STATION-RECLAIM", "station reclaims a wreck or prop in proportion to live drones, stops on pause or idle") {
	for (const bool prop : {false, true}) {
		Run r;
		const float k = prop ? 2 : 1;   // PARITY: a prop goes in half a wreck's time (PROP_TIME_MULT), so twice the value in the same steps
		r.world.features[5] = {true, prop, {8 * k, 4 * k}, {8 * k, 4 * k}};
		Input station = Change(Op::StationWork, 1, 5);
		station.on = true;
		station.value = 0.5f;
		r.walk.Apply(station);
		r.Step(0);
		KT1_CHECK(r.world.gained.m == 2 * k && r.world.gained.e == k);
		station.value = 1;
		r.walk.Apply(station);
		r.Step(3);
		KT1_CHECK(r.world.gained.m == 6 * k && r.world.gained.e == 3 * k);
		r.world.paused = true;
		r.walk.Apply(station);
		r.Step(6);
		r.world.paused = false;
		r.Step(9);
		KT1_CHECK(r.world.features[5].left.m == 2 * k && r.world.features[5].left.e == k);
	}
}

KT1_CASE("ECOB-WALK-BUILD", "a build asks its cost for the settle; the grant pays it, adds progress and health, and finishes") {
	Run r;
	r.world.building[1] = 2;
	r.Step(0);
	KT1_CHECK(r.pauses == std::vector<Await>{Await::Shields});
	// rate 10 over build time 100 at 10 settles a second: a hundredth; cost 200 and 400
	KT1_CHECK(r.world.asked.size() == 3 && std::fabs(r.world.asked[1] - 2) < 1e-5f && std::fabs(r.world.asked[2] - 4) < 1e-5f);
	r.walk.Grant(0, 0.5f, 0, r.world);
	KT1_CHECK(std::fabs(r.world.units[2].progress - 0.505f) < 1e-6f && r.world.units[2].health > 50);
	Amounts paid;
	KT1_CHECK(r.walk.PaidOf(2, paid) && std::fabs(paid.m - 101) < 1e-4f && std::fabs(paid.e - 202) < 1e-4f);
	KT1_CHECK(r.world.Did("param 1 1 50"));      // work_pct
	int32_t target = NONE;
	bool feature = true;
	KT1_CHECK(r.walk.Working(1, 3, target, feature) && target == 2 && !feature && !r.walk.Working(1, 4, target, feature));
	r.world.units[2].progress = 0.999f;
	r.world.asked.clear();
	r.Step(3);
	r.walk.Grant(0, 1, 3, r.world);
	KT1_CHECK(r.world.units[2].progress == 1.0f && !r.walk.PaidOf(2, paid));
	const auto events = r.walk.Drain();
	KT1_CHECK(events.size() == 1 && events[0].kind == EventKind::Built && events[0].unit == 2 && r.walk.Drain().empty());
	r.Step(4);                      // no settle: nothing pauses
	KT1_CHECK_EQ(r.pauses.size(), size_t(2));
}

KT1_CASE("ECOB-COMMAND-ARM", "ORD-006 v4 R2: an open commander arm must still turn before a build, repair or wreck gain") {
	// A fresh order on a fixed target, changing only the hull direction. Exercise Walk::SetupDone,
	// including d.command, the world bearing and the difference between an absent arm and explicit zero.
	enum class Job { Build, Repair, Reclaim };
	const auto first = [](Job job, float front, bool hasArm) {
		struct Facing: Small {
			float fx = 1;
			Place Where(UnitId id) override {
				Place p;
				if (id == 1) p.fx = fx;
				if (id == 2) p.x = 16;
				return p;
			}
		} world;
		world.fx = front;
		auto defs = Defs();
		defs[BUILDER].command = true;
		defs[BUILDER].hasArm = hasArm;
		defs[BUILDER].armUnfold = 0;   // REQ ORD-006 v4 R2
		auto v = Active();
		constexpr float RAD = 3.14159265358979f / 180.0f;
		// PARITY:G0-ORD, T0-LAND-CMD-A (1224 ecoframe, ten settles per second)
		v.armTurn = 360 * RAD;
		v.armOnTarget = 15 * RAD;
		v.armRefTick = 0.1f;
		v.workLatency = 2 * v.settleSteps;
		Walk walk;
		walk.Init(16, 2, v, defs, {CAPTURE_COMMAND});
		world.changed = [&](const Input& in) { walk.Apply(in); };
		world.Add(1, BUILDER, 0, 1, 100);
		walk.Apply(Change(Op::Existing, 1, NONE, BUILDER));
		if (job == Job::Reclaim) {
			world.features[5] = {true, false, {100, 0}, {100, 0}, 16, 0};
		} else {
			world.Add(2, SITE, 0, job == Job::Build ? 0.5f : 1.0f, 50);
			world.building[1] = 2;
		}
		for (int tick = 1; tick <= 12; ++tick) {
			const int now = tick * v.settleSteps;
			if (job == Job::Reclaim) walk.Apply(Change(Op::FeatureStep, 1, 5));
			Pending pending;
			while (walk.Step(now, world, pending)) {}
			if (job == Job::Reclaim) {
				if (world.gained.m > 0) return tick;
			} else if (!world.asked.empty()) {
				walk.Grant(0, 1, now, world);
				return world.units[2].health > 50 ? tick : 0;
			}
		}
		return 0;
	};
	for (const Job job : {Job::Build, Job::Repair, Job::Reclaim}) {
		const int ahead = first(job, 1, true);
		const int behind = first(job, -1, true);
		KT1_CHECK_EQ(ahead, 3);   // REQ ORD-006 v4 R2, first progress after two empty settles
		KT1_CHECK_EQ(behind - ahead, 5);   // five 36-degree turns to enter the 15-degree tolerance
		KT1_CHECK_EQ(first(job, 1, false), 1);
		KT1_CHECK_EQ(first(job, -1, false), 1);
	}
}

KT1_CASE("ECOB-WALK-RECLAIM", "a wreck gives its share and its gain goes to the economy; a finished unit pays nothing and leaves a wreck the order goes on to") {
	Run r;
	r.world.features[5] = {true, false, {100, 0}, {100, 0}};
	r.walk.Apply(Change(Op::FeatureStep, 1, 5));
	r.Step(0);
	// factor 4, rate 10, 10 settles a second, value 100: 4 per cent of the wreck
	KT1_CHECK(std::fabs(r.world.gained.m - 4) < 1e-5f && std::fabs(r.world.features[5].left.m - 96) < 1e-5f);
	r.world.Add(3, SITE, 1, 1, 0.5f);
	r.world.orders[1] = {true, true, false, 1, 3.0f};
	r.walk.Apply(Change(Op::ReclaimStep, 1, 3));
	const float before = r.world.gained.m, beforeE = r.world.gained.e;
	r.Step(3, [&](const Pending& p) {
		if (p.kind != Await::Wrecks) return;
		std::vector<int32_t> pending;
		r.walk.PendingWrecks(pending);
		Input made = Change(Op::WreckMade, pending.at(0), 5);
		made.on = true;
		r.walk.Apply(made);
	});
	// PARITY:faf-re CUnitReclaimTask: the drain pays nothing; the wreck does
	KT1_CHECK((r.pauses == std::vector<Await>{Await::Shields, Await::Shields, Await::Reclaimed, Await::Wrecks}));
	KT1_CHECK_EQ(r.world.cueCount, 1);
	KT1_CHECK(r.world.Did("reclaimed 3"));   // the rules hear that a reclaim took it (SP4b)
	KT1_CHECK(r.world.Did("destroy 3") && r.world.Did("order 1 5"));
	KT1_CHECK(r.world.gained.m == before && r.world.gained.e == beforeE);
}

// reclaim-wreck: a save taken while a finished unit is half drained loads, and the loaded walk ends it with its wreck
KT1_CASE("ECOB-WALK-RECLAIM-SAVE", "a save during the drain of a finished unit loads and the order still ends on its wreck") {
	using KT1::Core::Registry::Reader;
	using KT1::Core::Registry::Writer;
	Run r;
	r.world.Add(3, SITE, 1, 1, 50);
	r.world.features[5] = {true, false, {100, 0}, {100, 0}};   // the wreck it leaves
	r.world.orders[1] = {true, true, false, 1, 3.0f};
	int32_t now = 0;
	for (; now < 300 && r.world.units[3].health == 50; now += 3) {
		r.walk.Apply(Change(Op::ReclaimStep, 1, 3));
		r.Step(now);
	}
	KT1_CHECK(r.world.units[3].health < 50 && r.world.units[3].health > 0);
	Writer out;
	SaveAccess::Save(r.walk, out);
	const std::string bytes = out.Bytes();
	r.walk.Init(16, 2, Active(), Defs(), {CAPTURE_COMMAND});
	Reader in(bytes);
	KT1_CHECK(SaveAccess::Load(r.walk, in));
	KT1_CHECK(in.Ok() && in.AtEnd());
	const float before = r.world.gained.m;
	for (; now < 3000 && !r.world.Did("destroy 3"); now += 3) {
		r.walk.Apply(Change(Op::ReclaimStep, 1, 3));
		r.Step(now, [&](const Pending& p) {
			if (p.kind != Await::Wrecks) return;
			std::vector<int32_t> pending;
			r.walk.PendingWrecks(pending);
			Input made = Change(Op::WreckMade, pending.at(0), 5);
			made.on = true;
			r.walk.Apply(made);
		});
	}
	KT1_CHECK(r.world.Did("destroy 3") && r.world.Did("order 1 5"));
	KT1_CHECK(r.world.gained.m == before);
}

// The unit is gone and its wreck comes a step later: a save between the two keeps who goes on to it. The same for a paused
// builder, and for a wreck that was made but not yet handed over.
KT1_CASE("ECOB-RECLAIM-SAVE-GAP", "a save between the end of a unit and its wreck loads, and the order still goes on to the wreck") {
	using KT1::Core::Registry::Reader;
	using KT1::Core::Registry::Writer;
	for (const bool paused : {false, true}) {
		for (const bool madeFirst : {false, true}) {
			Run r;
			if (paused) r.world.pausedUnit = 1;
			r.world.Add(3, SITE, 1, 1, 0.5f);
			r.world.orders[1] = {true, true, false, 1, 3.0f};
			r.walk.Apply(Change(Op::ReclaimStep, 1, 3));
			r.Step(0);                                        // no answer yet: the wreck is not made
			KT1_CHECK(r.world.Did("destroy 3") && !r.world.Did("order 1 5"));
			Input made = Change(Op::WreckMade, 3, 5);
			made.on = true;
			r.world.features[5] = {true, false, {81, 0}, {81, 0}};
			if (madeFirst) r.walk.Apply(made);
			Writer out;
			SaveAccess::Save(r.walk, out);
			const std::string bytes = out.Bytes();
			r.walk.Init(16, 2, Active(), Defs(), {CAPTURE_COMMAND});
			Reader in(bytes);
			KT1_CHECK(SaveAccess::Load(r.walk, in) && in.Ok() && in.AtEnd());
			if (!madeFirst) r.walk.Apply(made);
			r.Step(3);
			KT1_CHECK(r.world.Did("order 1 5"));
			std::vector<int32_t> left;
			r.walk.PendingWrecks(left);
			KT1_CHECK(left.empty() && r.world.gained.m == 0);
		}
	}
}

KT1_CASE("ECOB-WALK-RECLAIM-REGEN", "reclaiming a finished unit also drains its self-heal") {
	float left[2] = {0, 0};
	for (int i = 0; i < 2; i++) {
		Run r;
		r.world.Add(3, SITE, 1, 1, 100);
		r.world.units[3].regenPerSecond = i ? 20.0f : 0.0f;
		r.world.orders[1] = {true, true, false, 1, 3.0f};
		r.walk.Apply(Change(Op::ReclaimStep, 1, 3));
		r.Step(0);
		left[i] = r.world.units[3].health;
	}
	// rate 10 settles a second: 20 a second of regeneration is 2 more health off per settle
	KT1_CHECK(std::fabs((left[0] - left[1]) - 2.0f) < 1e-3f);
}

KT1_CASE("ECOB-RECLAIM-HUD", "a short reclaim between whole seconds updates both rates and leaves both totals") {
	struct Readouts: Small {
		std::map<Param, float> values;
		float TeamValue(int32_t team, Param key) override { return team == 0 ? values[key] : 0; }
		void SetTeamValue(int32_t team, Param key, float value, bool) override {
			if (team == 0) values[key] = value;
		}
	} hud;
	Run r;
	r.to = &hud;
	hud.Add(1, BUILDER, 0, 1, 100);
	hud.features[5] = {true, false, {100, 200}, {100, 200}};
	r.walk.Apply(Change(Op::FeatureStep, 1, 5));
	r.Step(3);
	KT1_CHECK(hud.gained.m > 0 && hud.gained.e > 0);
	KT1_CHECK_EQ(hud.values[Param::ReclaimRateM], hud.gained.m * 10);
	KT1_CHECK_EQ(hud.values[Param::ReclaimRateE], hud.gained.e * 10);
	KT1_CHECK_EQ(hud.values[Param::ReclaimTotalM], hud.gained.m);
	KT1_CHECK_EQ(hud.values[Param::ReclaimTotalE], hud.gained.e);
	r.Step(6);
	KT1_CHECK_EQ(hud.values[Param::ReclaimRateM], 0.0f);
	KT1_CHECK_EQ(hud.values[Param::ReclaimRateE], 0.0f);
	KT1_CHECK_EQ(hud.values[Param::ReclaimTotalM], hud.gained.m);
	KT1_CHECK_EQ(hud.values[Param::ReclaimTotalE], hud.gained.e);
}

KT1_CASE("ECOB-RECLAIM-RATE", "an uninterrupted wreck keeps its starting build rate through a speed change and a save") {
	Run r;
	r.world.features[5] = {true, false, {100, 0}, {100, 0}};
	r.walk.Apply(Change(Op::FeatureStep, 1, 5));
	r.Step(0);
	Input faster = Change(Op::BuildSpeed, 1);
	faster.value = 20;
	r.walk.Apply(faster);
	KT1::Core::Registry::Writer out;
	SaveAccess::Save(r.walk, out);
	// Recreate the sole latency record to locate its v4 arm extension in this fixture.
	Latency latency;
	latency.Init(16);
	Latency::Call call;
	call.key = {WorkKind::Feature, 5};
	latency.Done(1, call);
	KT1::Core::Registry::Writer record;
	SaveAccess::Save(latency, record);
	const auto pos = out.Bytes().find(record.Bytes());
	KT1_CHECK(pos != std::string::npos);
	if (pos == std::string::npos) return;
	KT1_CHECK(out.Bytes().find(record.Bytes(), pos + 1) == std::string::npos);
	constexpr size_t armBytes = 3 + 2 * sizeof(float) + sizeof(int32_t);
	// the capture bank (v5) follows the empty roll-off, paid and capture ledgers; empty too, it is one count
	KT1::Core::Registry::Writer ledgers;
	SaveAccess::Save(Rolloff{}, ledgers);
	SaveAccess::Save(Paid{}, ledgers);
	SaveAccess::Save(Capture{}, ledgers);
	const size_t bank = pos + record.Bytes().size() + ledgers.Bytes().size();
	constexpr size_t bankBytes = sizeof(uint32_t);
	KT1_CHECK(out.Bytes().compare(pos + record.Bytes().size(), ledgers.Bytes().size(), ledgers.Bytes()) == 0);
	KT1_CHECK(out.Bytes().compare(bank, bankBytes, std::string(bankBytes, '\0')) == 0);
	for (uint32_t version = MIN_SAVE_VERSION; version <= SAVE_VERSION; ++version) {
		std::string bytes = out.Bytes();
		if (version < 5) bytes.erase(bank, bankBytes);
		if (version < 4) bytes.erase(pos + record.Bytes().size() - armBytes, armBytes);
		if (version == 2) bytes.resize(bytes.size() - sizeof(float));
		KT1::Core::Registry::Reader in(bytes);
		Run resume;
		KT1_CHECK(SaveAccess::Load(resume.walk, in, version) && in.AtEnd());
		resume.world.features[5] = r.world.features[5];
		resume.walk.Apply(Change(Op::FeatureStep, 1, 5));
		resume.Step(3);
		KT1_CHECK_EQ(resume.world.features[5].left.m, version == 2 ? 88.0f : 92.0f);
		resume.world.features[6] = {true, false, {100, 0}, {100, 0}};
		resume.walk.Apply(Change(Op::FeatureStep, 1, 6));
		resume.Step(6);
		KT1_CHECK_EQ(resume.world.features[6].left.m, 92.0f);
	}
}

KT1_CASE("ECOB-RECLAIM-ONCE", "a deferred feature deletion pays its last slice only once across several builders") {
	for (const bool prop : {false, true}) {
		Run r;
		r.world.deferDeletion = true;
		r.world.features[5] = {true, prop, {2, 1}, {2, 1}};
		r.world.Add(3, BUILDER, 0, 1, 100);
		r.walk.Apply(Change(Op::Existing, 3, NONE, BUILDER));
		r.walk.Apply(Change(Op::FeatureStep, 3, 5));
		r.walk.Apply(Change(Op::FeatureStep, 1, 5));
		r.Step(0);
		KT1_CHECK_EQ(r.world.cueCount, 1);
		KT1_CHECK_EQ(r.world.gained.m, 2.0f);
		KT1_CHECK_EQ(r.world.gained.e, 1.0f);
		KT1_CHECK_EQ(r.walk.Events().size(), size_t(1));
	}
}

KT1_CASE("ECOB-RECLAIM-PAUSE", "a queued reclaim step cannot run through pause, and full stores still offer gains to settlement") {
	Run r;
	r.world.features[5] = {true, false, {8, 4}, {8, 4}};
	r.world.stored = {1000, 1000};
	r.world.paused = true;
	r.walk.Apply(Change(Op::FeatureStep, 1, 5));
	r.Step(0);
	KT1_CHECK_EQ(r.world.features[5].left.m, 8.0f);
	KT1_CHECK_EQ(r.world.gained.e, 0.0f);
	r.world.paused = false;
	r.walk.Apply(Change(Op::FeatureStep, 1, 5));
	r.Step(3);
	KT1_CHECK_EQ(r.world.features[5].left.m, 4.0f);
	KT1_CHECK_EQ(r.world.gained.m, 4.0f);
	KT1_CHECK_EQ(r.world.gained.e, 2.0f);
}

KT1_CASE("ECOB-RECLAIM-RESUME", "ECO-008-I: a pause from 1 s to 3 s moves the end of a wreck from 5 s to 7 s, with no new start latency and the same rate") {
	// SF-ECO-8: factor 3, build rate 8, 120 mass: 2.4 a settle, ten settles a second
	enum class Break { Pause, LateStep, Stop };
	struct Seen { float at1 = 0, at3 = 0, all = 0; int gone = 0; };
	const auto play = [](Break kind) {
		Run r;
		auto v = Active();
		v.reclaimFactor = 3;
		v.reclaimLatency = static_cast<float>(9 * v.settleSteps);
		auto defs = Defs();
		defs[BUILDER].buildSpeed = 8;
		r.walk.Init(16, 2, v, defs, {CAPTURE_COMMAND});
		r.walk.Apply(Change(Op::Existing, 1, NONE, BUILDER));
		r.world.features[5] = {true, false, {120, 0}, {120, 0}};
		Seen seen;
		int first = 0;
		for (int tick = 1; tick <= 200; ++tick) {
			const int since = first > 0 ? tick - first + 1 : 0;     // settles from the first gain on
			const bool stopped = since > 10 && since <= 30;
			r.world.paused = stopped && kind != Break::Stop;
			if (since == 20 && kind == Break::Pause) {              // the job keeps the rate it began with (R1)
				Input faster = Change(Op::BuildSpeed, 1);
				faster.value = 16;
				r.walk.Apply(faster);
			}
			// the engine asks for no step in a pause, and may ask one settle late after it
			if (!stopped && !(kind == Break::LateStep && since == 31)) r.walk.Apply(Change(Op::FeatureStep, 1, 5));
			r.Step(tick * v.settleSteps);
			if (first == 0 && r.world.gained.m > 0) first = tick;
			const int done = first > 0 ? tick - first + 1 : 0;
			if (done == 10) seen.at1 = r.world.gained.m;
			if (done == 30) seen.at3 = r.world.gained.m;
			if (r.world.features.count(5) == 0) {
				seen.gone = done;
				break;
			}
		}
		seen.all = r.world.gained.m;
		return seen;
	};
	const Seen paused = play(Break::Pause);
	KT1_CHECK(std::fabs(paused.at1 - 24) < 1e-3f && std::fabs(paused.at3 - 24) < 1e-3f && std::fabs(paused.all - 120) < 1e-3f);
	KT1_CHECK(std::abs(paused.gone - 70) <= 1);                    // the case's own tolerance, one tick
	KT1_CHECK_EQ(play(Break::LateStep).gone, paused.gone + 1);
	KT1_CHECK_EQ(play(Break::Stop).gone, paused.gone + 9);         // a builder that left its wreck starts again (ORD-006 R2)
}

KT1_CASE("ECOB-BUILD-RESUME", "ORD-008 R2: a paused build goes on with the settle the pause ends, without a new start latency") {
	Run r;
	auto v = Active();
	v.workLatency = static_cast<float>(5 * v.settleSteps);
	r.walk.Init(16, 2, v, Defs(), {CAPTURE_COMMAND});
	r.walk.Apply(Change(Op::Existing, 1, NONE, BUILDER));
	r.world.building[1] = 2;
	for (int tick = 1; tick <= 16; ++tick) {
		r.world.paused = tick >= 8 && tick <= 12;
		r.world.asked.clear();
		r.Step(tick * v.settleSteps);
		KT1_CHECK_EQ(!r.world.asked.empty(), (tick >= 6 && tick <= 7) || tick >= 13);
	}
}

KT1_CASE("ECOB-RECLAIM-FULL-BANKS", "DS-000007: a prop and a unit reclaimed at a full store offer their whole mass to settlement (FAF banks it)") {
	Run r;
	r.world.features[5] = {true, true, {8, 4}, {8, 4}};
	r.world.stored = {1000, 1000};
	r.walk.Apply(Change(Op::FeatureStep, 1, 5));
	r.Step(0);
	KT1_CHECK(r.world.gained.m > 0.0f);
	KT1_CHECK_EQ(r.world.gained.m, 8.0f - r.world.features[5].left.m);
	Run u;
	u.world.stored = {1000, 1000};
	u.world.Add(3, SITE, 1, 0.5f, 50);
	u.world.orders[1] = {true, true, false, 1, 3.0f};
	u.walk.Apply(Change(Op::ReclaimStep, 1, 3));
	u.Step(3);
	KT1_CHECK(u.world.units[3].progress < 0.5f);
	KT1_CHECK(u.world.gained.m > 0.0f);
}

KT1_CASE("ECOB-WALK-RECLAIM-UNFINISHED", "an unfinished unit goes to a guard's step and to a one-target order") {
	for (const auto& order : {CommandFacts{true, true, true, 1, 3.0f},      // a step the engine made
	                          CommandFacts{true, true, false, 1, 3.0f}}) {  // the player's order
		Run r;
		r.world.Add(3, SITE, 1, 0.5f, 50);
		r.world.orders[1] = order;
		r.walk.Apply(Change(Op::ReclaimStep, 1, 3));
		r.Step(3);
		KT1_CHECK(r.world.units[3].progress < 0.5f);
	}
}

KT1_CASE("ECOB-RECLAIM-ORDER", "unit reclaim stops on target change, area order or an unreclaimable type") {
	Run r;
	r.world.Add(3, SITE, 1, 0.5f, 50);
	r.world.orders[1] = {true, true, false, 1, 2.0f};
	r.walk.Apply(Change(Op::ReclaimStep, 1, 3));
	r.Step(3);
	r.world.orders[1].first = 3;
	r.world.orders[1].params = 4;
	r.walk.Apply(Change(Op::ReclaimStep, 1, 3));
	r.Step(6);
	KT1_CHECK_EQ(r.world.units[3].progress, 0.5f);
	r.world.Add(4, BUILDER, 1, 1, 100);
	r.world.orders[1] = {true, true, false, 1, 4.0f};
	r.walk.Apply(Change(Op::ReclaimStep, 1, 4));
	r.Step(9);
	KT1_CHECK(r.world.units.contains(4) && r.world.units[4].health == 100);
	KT1_CHECK(r.world.gained.m == 0 && r.world.gained.e == 0);
}

KT1_CASE("ECOB-WALK-RECLAIM-PROTECTED", "a unit somebody is building takes no reclaim until the building stops") {
	Run r;
	r.world.Add(3, SITE, 1, 0.5f, 50);
	r.world.Add(4, BUILDER, 1, 1, 100);
	r.walk.Apply(Change(Op::Existing, 4, NONE, BUILDER));
	r.world.building[4] = 3;
	r.world.orders[1] = {true, true, false, 1, 3.0f};
	// The builder switched to construction since its previous reclaim callback.
	r.walk.Apply(Change(Op::ReclaimStep, 4, 2));
	r.walk.Apply(Change(Op::ReclaimStep, 1, 3));
	r.Step(3);
	KT1_CHECK(r.world.units[3].progress == 0.5f);
	r.world.building.erase(4);
	r.walk.Apply(Change(Op::ReclaimStep, 1, 3));
	r.Step(6);
	KT1_CHECK(r.world.units[3].progress < 0.5f);
}

// PARITY:faf-re CUnitReclaimTask.cpp:586-641 (no pause asked), :698-726 (asked for a prop only)
KT1_CASE("ECOB-RECLAIM-UNIT-PAUSED", "a paused builder goes on with a unit, finished or not, to its end, and holds at the wreck") {
	for (const float progress : {1.0f, 0.5f}) {
		Run free, held;
		held.world.pausedUnit = 1;
		for (Run* r : {&free, &held}) {
			r->world.Add(3, SITE, 1, progress, 100 * progress);
			r->world.orders[1] = {true, true, false, 1, 3.0f};
			r->walk.Apply(Change(Op::ReclaimStep, 1, 3));
			r->Step(0);
		}
		KT1_CHECK(held.world.units[3].health < 100 * progress);
		KT1_CHECK_EQ(held.world.units[3].health, free.world.units[3].health);
		KT1_CHECK_EQ(held.world.units[3].progress, free.world.units[3].progress);
		KT1_CHECK_EQ(held.world.gained.m, free.world.gained.m);
	}
	Run r;
	r.world.pausedUnit = 1;
	r.world.Add(3, SITE, 1, 1, 0.5f);
	r.world.orders[1] = {true, true, false, 1, 3.0f};
	r.walk.Apply(Change(Op::ReclaimStep, 1, 3));
	r.Step(0, [&](const Pending& p) {
		if (p.kind != Await::Wrecks) return;
		Input made = Change(Op::WreckMade, 3, 5);
		made.on = true;
		r.world.features[5] = {true, false, {81, 0}, {81, 0}};
		r.walk.Apply(made);
	});
	KT1_CHECK(r.world.Did("destroy 3") && r.world.Did("order 1 5"));
	r.walk.Apply(Change(Op::FeatureStep, 1, 5));
	r.Step(3);
	KT1_CHECK(r.world.features[5].left.m == 81 && r.world.gained.m == 0);
	r.world.pausedUnit = NONE;
	r.walk.Apply(Change(Op::FeatureStep, 1, 5));
	r.Step(6);
	KT1_CHECK(r.world.features[5].left.m < 81 && r.world.gained.m > 0);
}

// PARITY:faf-re CUnitReclaimTask.cpp:670-673 (the share left is the lower of health and progress), :698-712 (paid by the share
// removed, the health follows it)
KT1_CASE("ECOB-RECLAIM-DAMAGED-SITE", "a damaged unfinished unit pays only for the share its health still covers") {
	const auto all = [&](float health) {
		Run r;
		r.world.Add(3, SITE, 1, 0.5f, health);
		r.world.orders[1] = {true, true, false, 1, 3.0f};
		for (int32_t now = 0; now < 30000 && r.world.units.contains(3); now += 3) {
			r.walk.Apply(Change(Op::ReclaimStep, 1, 3));
			r.Step(now);
			if (r.world.units.contains(3))
				KT1_CHECK(std::fabs(r.world.units[3].health - 100 * r.world.units[3].progress) < 1e-3f);
		}
		KT1_CHECK(r.world.Did("destroy 3"));
		return r.world.gained;
	};
	const Amounts whole = all(50), hurt = all(20), over = all(54);   // 54: a new site's start health is above its share
	KT1_CHECK(whole.m > 0);
	KT1_CHECK(std::fabs(hurt.m - whole.m * 0.4f) < whole.m * 1e-3f && std::fabs(hurt.e - whole.e * 0.4f) <= whole.e * 1e-3f);
	KT1_CHECK(std::fabs(over.m - whole.m) < whole.m * 1e-3f);
}

// PARITY:faf-re CUnitReclaimTask TaskTick (Starting): a guard drains, but only a builder with the order ends the unit
KT1_CASE("ECOB-RECLAIM-GUARD", "a guard helps to drain a finished unit, leaves the last of it, and the builder with the order ends it") {
	Run r;
	r.world.Add(3, SITE, 1, 1, 50);
	r.world.orders[1] = {true, true, true, 1, 3.0f};        // an internal step that is no guard's
	r.walk.Apply(Change(Op::ReclaimStep, 1, 3));
	r.Step(0);
	KT1_CHECK_EQ(r.world.units[3].health, 50.0f);
	r.world.orders[1].guard = true;
	r.walk.Apply(Change(Op::ReclaimStep, 1, 3));
	r.Step(3);
	KT1_CHECK(r.world.units[3].health < 50);
	r.world.units[3].health = 0.5f;                         // less than one step takes
	r.walk.Apply(Change(Op::ReclaimStep, 1, 3));
	r.Step(6);
	KT1_CHECK(r.world.units.contains(3) && r.world.units[3].health == 0.5f);
	r.world.Add(4, BUILDER, 0, 1, 100);
	r.walk.Apply(Change(Op::Existing, 4, NONE, BUILDER));
	r.world.orders[4] = {true, true, false, 1, 3.0f};
	r.walk.Apply(Change(Op::ReclaimStep, 1, 3));
	r.walk.Apply(Change(Op::ReclaimStep, 4, 3));
	r.Step(9, [&](const Pending& p) {
		if (p.kind != Await::Wrecks) return;
		Input made = Change(Op::WreckMade, 3, 5);
		made.on = true;
		r.world.features[5] = {true, false, {81, 0}, {81, 0}};
		r.walk.Apply(made);
	});
	KT1_CHECK(r.world.Did("destroy 3") && r.world.Did("order 4 5") && !r.world.Did("order 1 5"));
	KT1_CHECK(r.world.gained.m == 0 && r.world.gained.e == 0);
}

// PARITY:faf-re CUnitReclaimTask.cpp:620-625: no wreck prop made, no further target. ECO-019 v3 leaves it open (OPEN-LR-6, OPEN-LR-7)
KT1_CASE("ECOB-RECLAIM-NO-WRECK", "a kind that leaves no wreck is removed: nothing is paid and no order is given") {
	Run r;
	r.world.Add(3, SITE, 1, 1, 0.5f);
	r.world.orders[1] = {true, true, false, 1, 3.0f};
	r.walk.Apply(Change(Op::ReclaimStep, 1, 3));
	r.Step(0, [&](const Pending& p) {
		if (p.kind == Await::Wrecks) r.walk.Apply(Change(Op::WreckMade, 3));   // `on` stays false: none was made
	});
	KT1_CHECK(r.world.Did("destroy 3") && r.world.gained.m == 0 && r.world.gained.e == 0);
	for (const std::string& d : r.world.done) KT1_CHECK(d.rfind("order ", 0) != 0);
	std::vector<int32_t> left;
	r.walk.PendingWrecks(left);
	KT1_CHECK(left.empty());
}

// PARITY:faf-re CUnitReclaimTask.cpp:456: the mark a repair sets (CUnitRepairTask.cpp:553) refuses reclaim only on a unit under
// construction; a finished one is drained while somebody repairs it.
KT1_CASE("BSTEP-REPAIR-RECLAIM", "a damaged finished unit somebody repairs is drained all the same") {
	Run r;
	r.world.Add(3, SITE, 1, 1.0f, 50);
	r.world.Add(4, BUILDER, 1, 1, 100);
	r.walk.Apply(Change(Op::Existing, 4, NONE, BUILDER));
	r.world.building[4] = 3;
	r.world.orders[1] = {true, true, false, 1, 3.0f};
	r.walk.Apply(Change(Op::ReclaimStep, 1, 3));
	r.Step(3);
	KT1_CHECK(r.world.gained.m == 0 && r.world.gained.e == 0 && r.world.units.contains(3));
	KT1_CHECK(r.world.units[3].health < 50);
}

// PARITY:faf-re CUnitReclaimTask: a finished unit in the air is no reclaim target; on the ground, or unfinished, it is.
KT1_CASE("BSTEP-AIRBORNE-NORECLAIM", "DS-000163: a finished aircraft takes no reclaim in the air, and does once landed") {
	Run r;
	r.world.Add(3, SITE, 1, 1.0f, 50);
	r.world.units[3].airborne = true;
	r.world.orders[1] = {true, true, false, 1, 3.0f};
	r.walk.Apply(Change(Op::ReclaimStep, 1, 3));
	r.Step(3);
	KT1_CHECK(r.world.gained.m == 0 && r.world.gained.e == 0 && r.world.units[3].health == 50);
	r.world.units[3].airborne = false;
	r.walk.Apply(Change(Op::ReclaimStep, 1, 3));
	r.Step(6);
	KT1_CHECK(!r.world.units.contains(3) || r.world.units[3].health < 50);
}

KT1_CASE("ECOB-MAKES-INSIDE", "a builder that drives builds only what it makes inside itself, and that at once, with no arm to aim") {
	for (const bool inside : {false, true}) {
		struct Driving: Small {
			Place Where(UnitId id) override {
				Place p;
				if (id == 1) { p.speed = 1; p.fz = 1; }
				return p;
			}
		} world;
		auto defs = Defs();
		defs[BUILDER].hasArm = true;
		Values v = Active();
		v.armTurn = 6.2831853f;
		v.workLatency = 6;
		Walk walk;
		walk.Init(16, 2, v, defs, {CAPTURE_COMMAND});
		world.changed = [&walk](const Input& in) { walk.Apply(in); };
		world.Add(1, BUILDER, 0, 1, 100);
		world.Add(2, SITE, 0, 0.5f, 50);
		walk.Apply(Change(Op::Existing, 1, NONE, BUILDER));
		world.building[1] = 2;
		for (int32_t now = 3; now <= 30; now += 3) {
			Input facts = Change(Op::Facts, NONE);
			if (inside) facts.facts.carriers = {1};
			walk.Apply(facts);
			world.asked.clear();
			Pending p;
			while (walk.Step(now, world, p)) {}
			KT1_CHECK_EQ(!world.asked.empty(), inside);
			if (!world.asked.empty()) walk.Grant(0, 1, now, world);
		}
	}
}

KT1_CASE("ECOB-HOVER-WORKS", "a hovering builder never stands still and works all the same; one on the ground must stop first") {
	for (const bool flies : {false, true}) {
		struct Drifting: Small {
			Place Where(UnitId id) override {
				Place p;
				if (id == 1) { p.speed = 1; p.fz = 1; }
				return p;
			}
		} world;
		auto defs = Defs();
		defs[BUILDER].canFly = flies;
		Values v = Active();
		v.workLatency = 6;
		Walk walk;
		walk.Init(16, 2, v, defs, {CAPTURE_COMMAND});
		world.changed = [&walk](const Input& in) { walk.Apply(in); };
		world.Add(1, BUILDER, 0, 1, 100);
		world.Add(2, SITE, 0, 0.5f, 50);
		walk.Apply(Change(Op::Existing, 1, NONE, BUILDER));
		world.building[1] = 2;
		for (int32_t now = 3; now <= 30; now += 3) {
			world.asked.clear();
			Pending p;
			while (walk.Step(now, world, p)) {}
			KT1_CHECK_EQ(!world.asked.empty(), flies && now >= 9);   // the latency of 6 from its first settle in reach
			if (!world.asked.empty()) walk.Grant(0, 1, now, world);
		}
	}
}

KT1_CASE("ECOB-CIRCLING-WORKS", "BP3b: a station's drone circles its job from the order on, never still: it works within half a second and goes on") {
	// On our air type (RR-12) a drone circles its work: 30 elmos off, 0.84 radians a second (its MinAirspeed ahead on the ring), its nose
	// up to 0.4 radians behind the job (KTurn 3 x 2, damping 3), the way round changing every 2.5 s
	struct Circling: Small {
		float at = 0, way = 1, behind = 0;
		Place Where(UnitId id) override {
			Place p;
			if (id != 1) return p;
			p.x = 30 * std::cos(at);
			p.z = 30 * std::sin(at);
			p.speed = 30 * 0.84f / 30;
			p.fx = -std::cos(at - behind);
			p.fz = -std::sin(at - behind);
			return p;
		}
	} world;
	auto defs = Defs();
	defs[BUILDER].canFly = true;
	defs[BUILDER].hasArm = true;   // PARITY: XEA3204_unit.bp:84-89, an arm that turns and unfolds nothing
	Values v = Active();
	v.workLatency = 6;             // PARITY: ord_roster.toml work_start_latency 2 ticks
	v.armTurn = 6.2831853f;        // PARITY: ord_roster.toml work_arm_turn_rate 360 degrees a second
	v.armOnTarget = 0.2618f;       // PARITY: ord_roster.toml work_arm_on_target 15 degrees
	Walk walk;
	walk.Init(16, 2, v, defs, {CAPTURE_COMMAND});
	world.changed = [&walk](const Input& in) { walk.Apply(in); };
	world.Add(1, BUILDER, 0, 1, 100);
	world.Add(2, SITE, 0, 0.01f, 50);
	walk.Apply(Change(Op::Existing, 1, NONE, BUILDER));
	world.building[1] = 2;
	int32_t first = 0, worked = 0;
	for (int32_t now = 3; now <= 300; now += 3) {
		if (now % 75 == 0) world.way = -world.way;
		world.at += world.way * 0.084f;
		world.behind += (world.way * 0.4f - world.behind) * 0.2f;
		world.asked.clear();
		Pending p;
		while (walk.Step(now, world, p)) {}
		if (world.asked.empty()) continue;
		if (first == 0) first = now;
		++worked;
		walk.Grant(0, 1, now, world);
	}
	KT1_CHECK(first > 0 && first <= 15);
	KT1_CHECK_EQ(worked, 100 - first / 3 + 1);   // and every settle from then on: its arm follows the job
}

KT1_CASE("ECOB-ARM-START-ONLY", "BP3b: the arm gates the start of a build, repair or reclaim; off its target later it neither stops nor restarts it") {
	// PARITY:faf-re CUnitMobileBuildTask.cpp:631, 681-690; CUnitRepairTask.cpp:545, 565; CUnitReclaimTask.cpp:645, 685
	enum class Job { Build, Repair, Wreck, Unit };
	for (const Job job : {Job::Build, Job::Repair, Job::Wreck, Job::Unit}) {
		struct Facing: Small {
			float fx = -1;
			Place Where(UnitId id) override {
				Place p;
				if (id == 1) p.fx = fx;
				if (id == 2) p.x = 16;
				return p;
			}
		} world;
		auto defs = Defs();
		defs[BUILDER].hasArm = true;
		Values v = Active();
		v.armTurn = 6.2831853f;
		v.armOnTarget = 0.2618f;
		v.workLatency = 6;
		Walk walk;
		walk.Init(16, 2, v, defs, {CAPTURE_COMMAND});
		world.changed = [&walk](const Input& in) { walk.Apply(in); };
		world.Add(1, BUILDER, 0, 1, 100);
		walk.Apply(Change(Op::Existing, 1, NONE, BUILDER));
		if (job == Job::Wreck) world.features[5] = {true, false, {1000, 0}, {1000, 0}, 16, 0};
		else world.Add(2, SITE, job == Job::Unit ? 1 : 0, job == Job::Repair ? 1.0f : 0.5f, 50);
		if (job == Job::Build || job == Job::Repair) world.building[1] = 2;
		if (job == Job::Unit) world.orders[1] = {true, true, false, 1, 2.0f};
		int first = 0, idle = 0;
		for (int tick = 1; tick <= 20; ++tick) {
			const int now = tick * v.settleSteps;
			if (first > 0) world.fx = -world.fx;   // the hull swings right round at every settle
			world.asked.clear();
			const float wreck = world.gained.m, progress = world.units[2].progress;
			if (job == Job::Wreck) walk.Apply(Change(Op::FeatureStep, 1, 5));
			if (job == Job::Unit) walk.Apply(Change(Op::ReclaimStep, 1, 2));
			Pending pending;
			while (walk.Step(now, world, pending)) {}
			const bool worked = job == Job::Wreck ? world.gained.m > wreck : job == Job::Unit ? world.units[2].progress < progress : !world.asked.empty();
			if (!world.asked.empty()) walk.Grant(0, 1, now, world);
			if (worked && first == 0) first = tick;
			if (!worked && first > 0) ++idle;
		}
		KT1_CHECK_EQ(first, 8);   // five turns of 36 degrees, then the latency
		KT1_CHECK_EQ(idle, 0);
	}
}

KT1_CASE("ECOB-RECLAIM-FIXED", "fixed-time construction protects the site even without a payment request") {
	Run r;
	r.world.Add(3, BUILDER, 0, 1, 100);
	r.walk.Apply(Change(Op::Existing, 3, NONE, BUILDER));
	r.world.building[3] = 2;
	Input facts = Change(Op::Facts, NONE);
	facts.facts.fixed.emplace_back(0, 1.0f);
	r.walk.Apply(facts);
	r.world.orders[1] = {true, true, false, 1, 2.0f};
	r.walk.Apply(Change(Op::ReclaimStep, 1, 2));
	r.Step(3);
	KT1_CHECK(r.world.asked.empty() && r.world.gained.m == 0 && r.world.gained.e == 0);
	KT1_CHECK_EQ(r.world.units[2].progress, 0.6f);
}

KT1_CASE("ECOB-GOD-BUILD", "God Mode: a build takes the given time at its whole normal cost, however many builders; a shortage slows it; others keep the rules") {
	const auto quick = [](Run& r) {
		Input facts = Change(Op::Facts, NONE);
		facts.facts.quick.emplace_back(0, 2.0f);
		r.walk.Apply(facts);
	};
	for (const int builders : {1, 3}) {
		Run r;
		r.world.units[2].progress = 0;
		r.world.units[2].health = 4;
		r.world.building[1] = 2;
		for (int id = 3; id < 2 + builders; ++id) {
			r.world.Add(id, BUILDER, 0, 1, 100);
			r.walk.Apply(Change(Op::Existing, id, NONE, BUILDER));
			r.world.building[id] = 2;
		}
		Amounts asked;
		int32_t settles = 0;
		for (int32_t now = 0; r.world.units[2].progress < 1 && settles < 100; now += 3, ++settles) {
			r.world.asked.clear();
			quick(r);
			r.Step(now);
			KT1_CHECK_EQ(r.world.asked.size(), size_t(3));   // one request a settle: 200 and 400 over 20 settles
			asked = {asked.m + r.world.asked[1], asked.e + r.world.asked[2]};
			r.walk.Grant(0, 1, now, r.world);
		}
		KT1_CHECK(settles == 20 || settles == 21);          // 2 s at 10 settles a second
		KT1_CHECK(std::fabs(asked.m - 200) < 1e-2f && std::fabs(asked.e - 400) < 1e-2f);
	}
	Run r;                                                  // half the money: half the pace, and only for what was paid
	r.world.building[1] = 2;
	quick(r);
	r.Step(0);
	r.walk.Grant(0, 0.5f, 0, r.world);
	KT1_CHECK(std::fabs(r.world.units[2].progress - 0.525f) < 1e-5f);
	r.world.asked.clear();                                  // the facts without the army: the rules again, a hundredth a settle
	r.walk.Apply(Change(Op::Facts, NONE));
	r.Step(3);
	KT1_CHECK(r.world.asked.size() == 3 && std::fabs(r.world.asked[1] - 2) < 1e-5f);
}

KT1_CASE("ECOB-GOD-REPAIR", "God Mode changes builds only: a repair keeps its rate and cost") {
	std::array<Amounts, 2> asked;
	for (const bool god : {false, true}) {
		Run r;
		r.world.building[1] = 2;
		r.world.units[2].progress = 1;
		r.world.units[2].beingBuilt = false;
		Input facts = Change(Op::Facts, NONE);
		if (god) facts.facts.quick.emplace_back(0, 2.0f);
		r.walk.Apply(facts);
		r.Step(0);
		KT1_CHECK_EQ(r.world.asked.size(), size_t(3));
		asked[god ? 1 : 0] = {r.world.asked[1], r.world.asked[2]};
	}
	KT1_CHECK(asked[0].m > 0 && asked[0].m == asked[1].m && asked[0].e == asked[1].e);
}

KT1_CASE("ECOB-WALK-CAPTURE", "a captor pays energy for its step; a complete capture pauses, replaces the unit and carries health") {
	Run r;
	r.world.Add(3, SITE, 1, 1, 60);
	Values v = Active();
	v.captureFactor = 1000;           // one step takes the whole unit
	Input values = Change(Op::Values, NONE);
	values.values = v;
	r.walk.Apply(values);
	r.walk.Apply(Change(Op::CaptureStep, 1, 3));
	r.Step(0);
	KT1_CHECK(r.world.asked.size() == 3 && r.world.asked[1] == 0.0f && std::fabs(r.world.asked[2] - 400) < 1e-3f);
	r.walk.Grant(0, 1, 0, r.world);
	r.walk.Apply(Change(Op::CaptureStep, 1, 3));
	r.pauses.clear();
	r.Step(3);
	KT1_CHECK((r.pauses == std::vector<Await>{Await::Shields, Await::Capture, Await::Captured}));
	KT1_CHECK(r.world.Did("destroy 3") && r.world.Did("create 7") && r.world.units[7].health == 60.0f);
	KT1_CHECK_EQ(r.world.cueCount, 0);
	KT1_CHECK(!r.world.Did("reclaimed 3"));   // a captured giant leaves no energy being
	const auto events = r.walk.Drain();
	KT1_CHECK(events.size() == 1 && events[0].kind == EventKind::Captured && events[0].other == 7 && events[0].team == 0);
}

// PARITY:faf-re CUnitCaptureTask::TaskTick: a target in the air ends the order before any work; on the ground it is captured.
KT1_CASE("ECOB-WALK-CAPTURE-AIRBORNE", "DS-000174: an aircraft in the air takes no capture and the order ends; landed, it is captured") {
	Run r;
	r.world.Add(3, SITE, 1, 1, 60);
	r.world.units[3].airborne = true;
	Values v = Active();
	v.captureFactor = 1000;
	Input values = Change(Op::Values, NONE);
	values.values = v;
	r.walk.Apply(values);
	r.walk.Apply(Change(Op::CaptureStep, 1, 3));
	r.Step(0);
	KT1_CHECK((r.world.ended == std::vector<std::pair<UnitId, UnitId>>{{1, 3}}));
	for (const float asked : r.world.asked) KT1_CHECK_EQ(asked, 0.0f);
	r.Step(3);
	KT1_CHECK(r.world.ended.size() == 1 && !r.world.Did("destroy 3") && r.world.units.contains(3));
	r.world.units[3].airborne = false;
	r.world.asked.clear();
	r.walk.Apply(Change(Op::CaptureStep, 1, 3));
	r.Step(6);
	r.walk.Grant(0, 1, 0, r.world);
	r.walk.Apply(Change(Op::CaptureStep, 1, 3));
	r.Step(9);
	KT1_CHECK(r.world.Did("destroy 3") && r.world.Did("create 7"));
	KT1_CHECK(r.world.ended.size() == 1);
}

KT1_CASE("ECOB-WALK-CAPTURE-TAKEOFF", "DS-000174: a target that takes off before the complete capture settles keeps its side, and the order ends") {
	Run r;
	r.world.Add(3, SITE, 1, 1, 60);
	Values v = Active();
	v.captureFactor = 1000;
	Input values = Change(Op::Values, NONE);
	values.values = v;
	r.walk.Apply(values);
	r.walk.Apply(Change(Op::CaptureStep, 1, 3));
	r.Step(0);
	r.walk.Grant(0, 1, 0, r.world);
	r.world.units[3].airborne = true;
	r.walk.Apply(Change(Op::CaptureStep, 1, 3));
	r.Step(3);
	KT1_CHECK(!r.world.Did("destroy 3") && r.world.units.contains(3) && !r.world.units.contains(7));
	KT1_CHECK((r.world.ended == std::vector<std::pair<UnitId, UnitId>>{{1, 3}}));
}

KT1_CASE("ECOB-WALK-CAPTURE-CARGO", "a captured transport's cargo is held before the destroy and boards the successor (DS-000045)") {
	Run r;
	r.world.Add(3, SITE, 1, 1, 60);
	r.world.held.aboard = {11};
	r.world.held.pieces = {2};
	r.world.held.stored = {12, 13};
	Values v = Active();
	v.captureFactor = 1000;
	Input values = Change(Op::Values, NONE);
	values.values = v;
	r.walk.Apply(values);
	r.walk.Apply(Change(Op::CaptureStep, 1, 3));
	r.Step(0);
	r.walk.Grant(0, 1, 0, r.world);
	r.walk.Apply(Change(Op::CaptureStep, 1, 3));
	r.Step(3);
	const std::vector<std::string> want = {"hold 3 0", "destroy 3", "create 7", "board 7 1 2"};
	std::vector<std::string> got;
	for (const std::string& d : r.world.done)
		if (d.rfind("hold", 0) == 0 || d.rfind("destroy", 0) == 0 || d.rfind("create", 0) == 0 || d.rfind("board", 0) == 0) got.push_back(d);
	KT1_CHECK(got == want);
}

KT1_CASE("ECOB-WALK-CAPTURE-EMPTY", "an empty transport's capture boards nothing (DS-000045 control)") {
	Run r;
	r.world.Add(3, SITE, 1, 1, 60);
	Values v = Active();
	v.captureFactor = 1000;
	Input values = Change(Op::Values, NONE);
	values.values = v;
	r.walk.Apply(values);
	r.walk.Apply(Change(Op::CaptureStep, 1, 3));
	r.Step(0);
	r.walk.Grant(0, 1, 0, r.world);
	r.walk.Apply(Change(Op::CaptureStep, 1, 3));
	r.Step(3);
	KT1_CHECK(r.world.Did("hold 3 0") && r.world.Did("create 7"));
	for (const std::string& d : r.world.done) KT1_CHECK(d.rfind("board", 0) != 0);
}

KT1_CASE("ECOB-WALK-CAPTURE-UNFINISHED", "an unfinished target is never captured: no energy is asked and it keeps its army, however often the step is reported") {
	Run r;
	r.world.Add(3, SITE, 1, 0.5f, 30);   // DS-000115 (37f5010e96, PARITY:faf-re Sim.cpp ProcessUnitCommand): a being-built target is refused
	r.walk.Apply(Change(Op::CaptureStep, 1, 3));
	r.Step(0);
	KT1_CHECK(r.world.asked.empty());
	r.walk.Grant(0, 1, 0, r.world);
	r.walk.Apply(Change(Op::CaptureStep, 1, 3));
	r.Step(3);
	KT1_CHECK(r.world.asked.empty() && !r.world.Did("destroy 3") && !r.world.Did("create 7"));
	KT1_CHECK(r.world.units[3].team == 1);
}

// ECO-010 v4 R3: every captor pays E / Ti a step until the fastest is done. Runs `rates` to the hand-over.
static float CaptureEnergy(KT1::Test::Case& testCase, const std::vector<float>& rates, int steps) {
	Run r;
	auto defs = Defs();
	defs[SITE].buildTime = 400;
	defs[SITE].energy = 600;
	Values values = Active();
	values.captureFactor = 1.5f;
	r.walk.Init(16, 2, values, defs, {CAPTURE_COMMAND});
	r.world.Add(3, SITE, 1, 1, 60);
	std::vector<int32_t> ids = {1};
	for (int32_t id = 4; ids.size() < rates.size(); ++id) {
		r.world.Add(id, BUILDER, 0, 1, 100);
		ids.push_back(id);
	}
	for (size_t i = 0; i < ids.size(); ++i) {
		Input speed = Change(Op::BuildSpeed, ids[i]);
		speed.value = rates[i];
		r.walk.Apply(speed);
	}
	float energy = 0;
	for (int i = 0; i < steps; ++i) {
		r.world.asked.clear();
		for (const int32_t id : ids) r.walk.Apply(Change(Op::CaptureStep, id, 3));
		r.Step(3 * i);
		KT1_CHECK(r.world.asked.size() == 3 * ids.size() && !r.world.Did("destroy 3"));
		for (size_t k = 0; k + 2 < r.world.asked.size(); k += 3) {
			KT1_CHECK(r.world.asked[k + 1] == 0);
			energy += r.world.asked[k + 2];
		}
		for (uint32_t tag = 0; tag < ids.size(); ++tag) r.walk.Grant(tag, 1, 3 * i, r.world);
	}
	r.Step(3 * steps);
	r.Step(3 * steps + 3);
	KT1_CHECK_EQ(std::count(r.world.done.begin(), r.world.done.end(), std::string("destroy 3")), 1);
	KT1_CHECK_EQ(std::count(r.world.done.begin(), r.world.done.end(), std::string("create 7")), 1);
	return energy;
}

KT1_CASE("ECOB-WALK-CAPTURE-MULTI", "unequal captors finish in half the faster unit's time, each paying its own rate") {
	// 4 + 8: Ti 666 and 333, 167 steps: 600 x 167 x (1/333 + 1/666)
	KT1_CHECK(std::fabs(CaptureEnergy(testCase, {4, 8}, 167) - 451.3514f) < 0.01f);
	// 8 + 8 + 4: Ti 333, 333 and 666, 111 steps: five sixths of the cost
	KT1_CHECK(std::fabs(CaptureEnergy(testCase, {8, 8, 4}, 111) - 500.0f) < 0.01f);
	// equal captors pay the target's cost once
	KT1_CHECK(std::fabs(CaptureEnergy(testCase, {4, 4}, 333) - 600.0f) < 0.01f);
	// short jobs, the last tick whole. Ti 3 and 4, two ticks: 2 x (1/3 + 1/4) = 7/6 of the cost
	KT1_CHECK(std::fabs(CaptureEnergy(testCase, {800, 600}, 2) - 700.0f) < 0.01f);
	// an equal pair whose Ti = 3 does not divide by two: two ticks, four thirds of the cost
	KT1_CHECK(std::fabs(CaptureEnergy(testCase, {800, 800}, 2) - 800.0f) < 0.01f);
}

// captor 1 of army 0 and captor 4 of army 2 on army 1's unit, work 400 and energy 600
static void CaptureTwoArmies(Run& r, float first, float second) {
	auto defs = Defs();
	defs[SITE].buildTime = 400;
	defs[SITE].energy = 600;
	Values values = Active();
	values.captureFactor = 1.5f;
	r.walk.Init(16, 3, values, defs, {CAPTURE_COMMAND});
	r.world.Add(3, SITE, 1, 1, 60);
	r.world.Add(4, BUILDER, 2, 1, 100);
	for (const int32_t id : {1, 4}) {
		Input speed = Change(Op::BuildSpeed, id);
		speed.value = id == 1 ? first : second;
		r.walk.Apply(speed);
	}
}

KT1_CASE("ECOB-WALK-CAPTURE-ARMIES", "each captor's army is asked for that captor's own steps") {
	Run r;
	CaptureTwoArmies(r, 800, 600);
	for (int i = 0; i < 2; ++i) {
		for (const int32_t id : {1, 4}) r.walk.Apply(Change(Op::CaptureStep, id, 3));
		r.Step(3 * i);
		for (uint32_t tag = 0; tag < 2; ++tag) r.walk.Grant(tag, 1, 3 * i, r.world);
	}
	KT1_CHECK(std::fabs(r.world.askedBy[0] - 400.0f) < 0.01f);
	KT1_CHECK(std::fabs(r.world.askedBy[2] - 300.0f) < 0.01f);
	KT1_CHECK_EQ(r.world.askedBy[1], 0.0f);
}

KT1_CASE("ECOB-WALK-CAPTURE-SHORTAGE", "a starved captor stalls; one sharing its store asks only for the rest of its step, which counts once it is paid in full") {
	Run r;
	CaptureTwoArmies(r, 4, 8);   // Ti 666 and 333
	float progress = 0;
	float rest = 600.0f / 333;   // CEconomy.cpp:236-242, 458-459: the next ask is what the last grant left open
	for (int i = 0; i < 8; ++i) {
		r.world.asked.clear();
		for (const int32_t id : {1, 4}) r.walk.Apply(Change(Op::CaptureStep, id, 3));
		r.Step(3 * i);
		KT1_CHECK(r.world.asked.size() == 6 && std::fabs(r.world.asked[2] - 600.0f / 666) < 1e-4f);
		KT1_CHECK(std::fabs(r.world.asked[5] - rest) < 1e-4f);
		rest *= 0.5f;
		r.walk.Grant(0, 0, 3 * i, r.world);        // army 0 has nothing
		r.walk.Grant(1, 0.5f, 3 * i, r.world);     // army 2: other consumers leave half
		KT1_CHECK(r.walk.CaptureProgress(3, progress) && progress == 0.0f);   // CUnitCaptureTask.cpp:465
	}
	r.world.asked.clear();
	for (const int32_t id : {1, 4}) r.walk.Apply(Change(Op::CaptureStep, id, 3));
	r.Step(24);
	KT1_CHECK(r.world.asked.size() == 6 && std::fabs(r.world.asked[5] - rest) < 1e-4f);
	r.walk.Grant(0, 0, 24, r.world);
	r.walk.Grant(1, 1, 24, r.world);               // the rest paid in full: the step counts
	KT1_CHECK(r.walk.CaptureProgress(3, progress) && std::fabs(progress - 2.0f / 333) < 1e-5f);   // two captors on the target move it two ticks
}

KT1_CASE("ECOB-WALK-CAPTURE-COST", "cargo adds time and cost, partial grants accumulate, zero supply halts work and a step counts once paid in full") {
	Run r;
	r.world.Add(3, SITE, 1, 1, 60);
	r.world.cargo.defs.push_back(SITE);
	float progress = 0;
	const std::array<float, 4> asks = {8, 4, 4, 2};        // CEconomy.cpp:236-242, 458-459: only what is still missing
	const std::array<float, 4> grants = {0.5f, 0, 0.5f, 1};
	for (int i = 0; i < 4; ++i) {
		r.walk.Apply(Change(Op::CaptureStep, 1, 3));
		r.Step(3 * i);
		KT1_CHECK(!r.world.asked.empty() && std::fabs(r.world.asked.back() - asks[i]) < 1e-4f);
		r.walk.Grant(0, grants[i], 3 * i, r.world);
		KT1_CHECK(r.walk.CaptureProgress(3, progress));
		KT1_CHECK(progress == (i == 3 ? 0.01f : 0.0f));     // CUnitCaptureTask.cpp:465
	}
}

namespace {

// CMD-006 v5 SF-006: a commander of rate 10 (unit 1), a target of work 400 and 800 energy (unit 3), factor 2
struct Captors: Run {
	float energy = 0;     // drawn so far
	float mass = 0;       // asked for so far
	float crowd = 1;      // the share other consumers leave of whatever is asked

	explicit Captors(float second = 0) {
		auto defs = Defs();
		defs[SITE].buildTime = 400;
		defs[SITE].energy = 800;
		walk.Init(16, 2, Active(), defs, {CAPTURE_COMMAND});
		world.Add(3, SITE, 1, 1, 60);
		Rate(1, 10);
		if (second > 0) {
			world.Add(4, BUILDER, 0, 1, 100);
			Rate(4, second);
		}
	}
	void Rate(int32_t id, float rate) {
		Input speed = Change(Op::BuildSpeed, id);
		speed.value = rate;
		walk.Apply(speed);
	}
	// one settle; `income` is the energy the empty store gets per settle, none: a full store
	void Settle(int i, float income = -1) {
		world.asked.clear();
		walk.Apply(Change(Op::CaptureStep, 1, 3));
		if (world.units.contains(4)) walk.Apply(Change(Op::CaptureStep, 4, 3));
		Step(3 * i);
		if (world.asked.empty()) return;
		mass += world.asked[1];
		const float want = world.asked[2];
		const float share = crowd * (income < 0 || want <= income ? 1.0f : income / want);
		energy += want * share;
		walk.Grant(0, share, 3 * i, world);
	}
	int Until(int most, float income = -1) {   // settles until the target changes hands
		for (int i = 0; i <= most; ++i) {
			Settle(i, income);
			if (world.Did("create 7")) return i;
		}
		return -1;
	}
};

} // namespace

KT1_CASE("CMD-006-H", "capture alone at a full store: 10 x 400 / (2 x 10) steps, 800 energy spread evenly, no mass") {
	Captors r;
	r.Settle(0);
	KT1_CHECK(std::fabs(r.energy - 4) < 1e-4f);
	Captors whole;
	KT1_CHECK_EQ(whole.Until(250), 200);   // paid in settles 0 to 199, handed over in the next
	KT1_CHECK(std::fabs(whole.energy - 800) < 0.02f && whole.mass == 0.0f);
}

KT1_CASE("CMD-006-I", "a second captor of half the rate: the commander counts two a step and is done in half the steps") {
	Captors r(5);
	KT1_CHECK_EQ(r.Until(250), 100);
}

KT1_CASE("CMD-006-J", "an empty store with half the income a step needs: a step every second settle, twice the time, the same energy") {
	Captors r;
	float progress = 0;
	r.Settle(0, 2);
	KT1_CHECK(r.walk.CaptureProgress(3, progress) && progress == 0.0f);
	r.Settle(1, 2);
	KT1_CHECK(r.walk.CaptureProgress(3, progress) && std::fabs(progress - 0.005f) < 1e-6f);
	Captors whole;
	const int done = whole.Until(500, 2);
	KT1_CHECK(done >= 399 && done <= 402);
	KT1_CHECK(std::fabs(whole.energy - 800) < 0.1f);
}

KT1_CASE("ECOB-CAPTURE-CROWD", "beside others at 75 % supply each settle pays three quarters of the rest: 10 to 14 settles a step") {
	Captors r;
	r.crowd = 0.75f;
	int first = 0;
	for (float progress = 0; first < 40 && progress <= 0; ++first) {
		r.Settle(first);
		KT1_CHECK(r.walk.CaptureProgress(3, progress));
	}
	KT1_CHECK(first >= 10 && first <= 14);   // CEconomy.cpp:458-459, CUnitCaptureTask.cpp:465
	KT1_CHECK(std::fabs(r.energy - 4) < 1e-3f);
}

KT1_CASE("CMD-006-K", "a paused builder asks for nothing and gains nothing, then goes on from the same fraction") {
	Run r;
	r.world.building[1] = 2;
	r.Step(0);
	KT1_CHECK(!r.world.asked.empty());
	r.walk.Grant(0, 1, 0, r.world);
	const float before = r.world.units[2].progress;
	KT1_CHECK(before > 0.5f);
	r.world.paused = true;
	for (int i = 1; i <= 5; ++i) {
		r.world.asked.clear();
		r.Step(3 * i);
		KT1_CHECK(r.world.asked.empty() && r.world.units[2].progress == before);
	}
	r.world.paused = false;
	r.Step(18);
	KT1_CHECK(!r.world.asked.empty());
	r.walk.Grant(0, 1, 18, r.world);
	KT1_CHECK(std::fabs(r.world.units[2].progress - before - (before - 0.5f)) < 1e-5f);
}

KT1_CASE("CMD-006-F2", "a wreck of 50 mass is used up at the same step with a full mass store as with an empty one") {
	const auto steps = [](float stored, float& gained) {
		Run r;
		r.world.stored = {stored, 0};
		r.world.features[5] = {true, false, {50, 0}, {50, 0}};
		for (int i = 0; i < 40; ++i) {
			r.walk.Apply(Change(Op::FeatureStep, 1, 5));
			r.Step(3 * i);
			gained = r.world.gained.m;
			if (!r.world.features.contains(5)) return i + 1;
		}
		return -1;
	};
	float into = 0, over = 0;
	const int empty = steps(0, into);
	KT1_CHECK_EQ(empty, 13);   // 4 a step (factor 4 x rate 10 x 0.1 s), the last step gives what is left
	KT1_CHECK_EQ(steps(1000, over), empty);
	KT1_CHECK(std::fabs(into - 50) < 1e-3f && std::fabs(over - 50) < 1e-3f);   // all offered: settlement fills the store, shares or drops it
}

KT1_CASE("ECOB-WALK-CAPTURE-CAP", "a blocked transfer leaves the target intact without a carry pause or success event") {
	Run r;
	r.world.Add(3, SITE, 1, 1, 60);
	r.world.mayCreate = false;
	Input speed = Change(Op::BuildSpeed, 1);
	speed.value = 1000;
	r.walk.Apply(speed);
	r.walk.Apply(Change(Op::CaptureStep, 1, 3));
	r.Step(0);
	r.walk.Grant(0, 1, 0, r.world);
	r.pauses.clear();
	r.Step(3);
	KT1_CHECK(r.pauses == std::vector<Await>{Await::Shields});
	KT1_CHECK(r.world.units[3].team == 1 && r.world.shown.at(3) == 0 && r.walk.Drain().empty());
	// DS-000093: the refused captor's order ends, and no further step restarts the capture
	KT1_CHECK((r.world.ended == std::vector<std::pair<UnitId, UnitId>>{{1, 3}}));
	const size_t asked = r.world.asked.size();
	r.Step(3);
	KT1_CHECK(r.world.asked.size() == asked);
}

KT1_CASE("ECOB-WALK-CAPTURE-UNBUILT", "a capture order on a unit still being built is refused and no step runs") {
	Run r;
	r.world.Add(3, SITE, 1, 0.5f, 60);   // DS-000115: FAF refuses capture of a being-built target
	const CommandAsk ask{1, CAPTURE_COMMAND, false, 1, {3.0f, 0, 0, 0}};
	KT1_CHECK(!r.walk.AllowCommand(ask, r.world));
	r.walk.Apply(Change(Op::CaptureStep, 1, 3));
	r.Step(0);
	KT1_CHECK(r.world.asked.empty());
}

KT1_CASE("ECOB-WALK-CAPTURE-ALLIED", "capture refuses allied orders and in-progress requests after an alliance change") {
	Run r;
	r.world.Add(3, SITE, 1, 1, 60);
	const CommandAsk ask{1, CAPTURE_COMMAND, false, 1, {3.0f, 0, 0, 0}};
	KT1_CHECK(r.walk.AllowCommand(ask, r.world));
	r.world.allies = true;
	KT1_CHECK(!r.walk.AllowCommand(ask, r.world));
	r.walk.Apply(Change(Op::CaptureStep, 1, 3));
	r.Step(0);
	KT1_CHECK(r.world.asked.empty());
}

KT1_CASE("ECOB-WALK-CAPTURE-PENDING", "a stop, death or transfer before the first settle cancels the pending step") {
	Run r;
	r.world.Add(3, SITE, 1, 1, 60);
	r.walk.Apply(Change(Op::CaptureStep, 1, 3));
	KT1_CHECK(r.walk.AllowCommand({1, 10, false, 0, {}}, r.world));
	r.Step(0);
	r.walk.Apply(Change(Op::CaptureStep, 1, 3));
	r.walk.Apply(Change(Op::Given, 3));
	r.Step(3);
	r.walk.Apply(Change(Op::CaptureStep, 1, 3));
	r.walk.Apply(Change(Op::Destroyed, 3));
	r.Step(6);
	KT1_CHECK(r.world.asked.empty());
}

KT1_CASE("ECOB-UNIT-PROTECTION", "02-086 scripts can veto capture or reclaim on one unit without changing its peers") {
	Run r;
	r.world.Add(3, SITE, 1, 1, 60);
	r.world.Add(4, SITE, 1, 1, 60);
	const CommandAsk ask{1, CAPTURE_COMMAND, false, 1, {3.0f, 0, 0, 0}};
	KT1_CHECK(r.walk.AllowCommand(ask, r.world));
	r.walk.Apply(Change(Op::CaptureStep, 1, 3));
	r.Step(0);
	r.walk.Grant(0, 1, 0, r.world);
	float progress = 0;
	KT1_CHECK(r.walk.CaptureProgress(3, progress));
	r.world.units[3].noCapture = true;
	KT1_CHECK(!r.walk.AllowCommand(ask, r.world));
	r.walk.Apply(Change(Op::CaptureStep, 1, 3));
	r.Step(3);
	KT1_CHECK(!r.walk.CaptureProgress(3, progress) && r.world.shown[3] == 0);
	KT1_CHECK(r.walk.AllowCommand({1, CAPTURE_COMMAND, false, 1, {4.0f}}, r.world));
	r.world.units[3].noCapture = false;
	KT1_CHECK(r.walk.AllowCommand(ask, r.world));
	r.walk.Apply(Change(Op::ReclaimStep, 1, 3));
	r.world.orders[1] = {true, true, false, 1, 3.0f};
	r.world.units[3].noReclaim = true;
	r.Step(6);
	KT1_CHECK(r.world.units[3].health == 60);
	r.world.units[3].noReclaim = false;
	r.walk.Apply(Change(Op::ReclaimStep, 1, 3));
	r.Step(9);
	KT1_CHECK(r.world.units[3].health < 60);
}

KT1_CASE("ECOB-WALK-ALLOW", "another order drops a captor's work; a queued one keeps it; capture and deposit orders are judged") {
	Run r;
	r.world.Add(3, SITE, 1, 1, 60);
	r.walk.Apply(Change(Op::CaptureStep, 1, 3));
	r.Step(0);
	r.walk.Grant(0, 1, 0, r.world);
	float progress = 0;
	KT1_CHECK(r.walk.CaptureProgress(3, progress) && progress > 0);
	r.world.Add(4, BUILDER, 1, 1, 60);         // not capturable
	KT1_CHECK(!r.walk.AllowCommand({1, CAPTURE_COMMAND, false, 1, {4.0f, 0, 0, 0}}, r.world));
	KT1_CHECK(r.walk.CaptureProgress(3, progress) && progress > 0);
	CommandAsk ask{1, 10, true, 0, {}};
	KT1_CHECK(r.walk.AllowCommand(ask, r.world) && r.walk.CaptureProgress(3, progress));
	ask.queued = false;
	KT1_CHECK(r.walk.AllowCommand(ask, r.world) && !r.walk.CaptureProgress(3, progress));
	const CreationAsk site{VICTIM, true, 40, 40, 0};
	KT1_CHECK(!r.walk.AllowCreation(site, r.world));      // no deposit there
	Input points = Change(Op::Points, NONE);
	points.points = {{40, 40, 0, 0}};
	r.walk.Apply(points);
	KT1_CHECK(r.walk.AllowCreation(site, r.world));
}

KT1_CASE("ECOB-WALK-HYDRO", "a hydrocarbon kind's order needs a hydrocarbon spot: a mass point is not enough") {
	Run r;
	Input mass = Change(Op::Points, NONE);
	mass.points = {{40, 40, 0, 0}};
	r.walk.Apply(mass);
	const CommandAsk order{1, -HYDRO, false, 4, {40.0f, 0.0f, 40.0f, 0.0f}};
	const CreationAsk site{HYDRO, true, 40, 40, 0};
	KT1_CHECK(!r.walk.AllowCommand(order, r.world) && !r.walk.AllowCreation(site, r.world));
	Input hydro = Change(Op::HydroPoints, NONE);
	hydro.points = {{40, 40, 0, 0}};
	r.walk.Apply(hydro);
	KT1_CHECK(r.walk.AllowCommand(order, r.world) && r.walk.AllowCreation(site, r.world));
	CommandAsk off = order;
	off.p[0] = 72.0f;                       // three cells east: clear of the spot
	KT1_CHECK(!r.walk.AllowCommand(off, r.world) && !r.walk.AllowCreation({HYDRO, true, 72, 40, 0}, r.world));
}

namespace {

// a run as the adapter records one: every change, call and World answer
std::vector<std::vector<uint8_t>> Recorded(std::vector<Noted>& notes) {
	std::vector<std::vector<uint8_t>> rows;
	Run r;
	Trace::Bytes b;
	const auto keep = [&](std::span<const uint8_t> row) { rows.emplace_back(row.begin(), row.end()); };
	const auto send = [&] {
		keep(b.View());
		b.Clear();
	};
	Recorder recorder(r.world, keep);
	const auto apply = [&](const Input& in) {
		PutInput(b, in);
		send();
		r.walk.Apply(in);
	};
	const std::vector<DefFacts> defs = Defs();
	PutInit(b, 16, 2, Active(), defs, {CAPTURE_COMMAND});
	send();
	r.world.changed = apply;                  // a change raised inside a write
	r.walk.Init(16, 2, Active(), defs, {CAPTURE_COMMAND});
	apply(Change(Op::Existing, 1, NONE, BUILDER));
	r.world.factors = {0.5f, 0.25f};   // factors travel through Recorder and Replayer
	r.world.building[1] = 2;
	r.world.units[2].progress = 0.999f;
	r.world.Add(3, SITE, 1, 1, 0.5f);
	r.world.orders[1] = {true, true, false, 1, 3.0f};
	r.world.Add(4, SITE, 1, 0.5f, 50);
	r.world.Add(5, BUILDER, 0, 1, 100);
	apply(Change(Op::Existing, 5, NONE, BUILDER));
	Input station = Change(Op::StationWork, 5, 2);
	station.value = 0.5f;
	for (const int32_t now : {0, 3, 6, 9}) {
		if (now == 3) apply(station);
		// last, a refused step: the builder's current order is no reclaim
		if (now == 9) r.world.orders[1] = {true, false, true, 1, 4.0f};
		apply(Change(Op::ReclaimStep, 1, now == 9 ? 4 : 3));
		Pending p;
		PutStep(b, now);
		send();
		while (r.walk.Step(now, recorder, p)) {
			PutStep(b, now);
			send();
		}
		PutGrant(b, 0, 1, now);
		send();
		r.walk.Grant(0, 1, now, recorder);
		PutCommand(b, {1, 10, false, 0, {}});
		send();
		r.walk.AllowCommand({1, 10, false, 0, {}}, recorder);
	}
	notes = r.world.notes;
	return rows;
}

class BuildStepsReplay: public Trace::ReplaySystem {
public:
	void Input(std::string_view column, Trace::ByteReader& bytes, int32_t) override {
		if (column == "log") replay.Add(bytes.Take(bytes.Left()));
	}
	void EndStep(int32_t, Trace::Outputs& out) override {
		replay.Run();
		for (const Noted& n : replay.Computed())
			out.Give(COLUMN_NAMES[static_cast<size_t>(n.column)], {n.id, n.index, 0}, {{n.value}});
		replay.Computed().clear();
		if (replay.Failed() && !told) out.Give("replay_lost", {0, 0, 0}, {{1.0f}});     // a difference of its own
		told = replay.Failed();
	}

private:
	Replayer replay;
	bool told = false;
};

} // namespace

KT1_TRACE_CASE(BuildSteps, "BuildSteps.kt1t") { return std::make_unique<BuildStepsReplay>(); }

KT1_CASE("ECOB-REPLAY", "a recorded run replays with every column the same, changes inside writes included") {
	std::vector<Noted> notes;
	const std::vector<std::vector<uint8_t>> rows = Recorded(notes);
	Replayer replay;
	for (const auto& row : rows) replay.Add(row);
	replay.Run();
	KT1_CHECK(!replay.Failed());
	KT1_CHECK(notes.size() > 6 && replay.Computed().size() == notes.size());
	bool same = replay.Computed().size() == notes.size();
	for (size_t i = 0; same && i < notes.size(); ++i) {
		const Noted& a = notes[i];
		const Noted& b = replay.Computed()[i];
		same = a.column == b.column && a.id == b.id && a.index == b.index && a.value == b.value;
	}
	KT1_CHECK(same);
	size_t wrong = rows.size();                // a write the walk does not make: the last byte of a write's arguments
	for (size_t i = 0; i < rows.size(); ++i)
		if (static_cast<Row>(rows[i].front()) == Row::Return && rows[i].size() > 2
				&& static_cast<Write>(rows[i][1]) != Write::Create) wrong = i;
	KT1_CHECK(wrong < rows.size());
	Replayer other;
	for (size_t i = 0; i < rows.size(); ++i) {
		std::vector<uint8_t> row = rows[i];
		if (i == wrong) row.back() ^= 1;
		other.Add(row);
	}
	other.Run();
	KT1_CHECK(other.Failed());
	Replayer cut;                              // a missing answer ends it
	for (size_t i = 0; i < rows.size(); ++i)
		if (i != rows.size() / 2) cut.Add(rows[i]);
	cut.Run();
	KT1_CHECK(cut.Failed() || cut.Computed().size() != notes.size());
}

KT1_CASE("ECOB-WALK-TRACE-UNIT", "a unit's trace row carries the vetoes and airborne; a row without them keeps its older, shorter form") {
	size_t plain = 0;
	for (int bits = 0; bits < 8; ++bits) {
		UnitFacts in;
		in.exists = true;
		in.def = SITE;
		in.health = 30;
		in.regenPerSecond = 2;
		in.noCapture = (bits & 1) != 0;
		in.noReclaim = (bits & 2) != 0;
		in.airborne = (bits & 4) != 0;
		Trace::Bytes bytes;
		Fields::Put put{bytes};
		Fields::Each(put, in);
		if (bits == 0) plain = bytes.Size();
		KT1_CHECK(bytes.Size() == plain + (in.airborne ? 3 : (bits != 0 ? 2 : 0)));
		Trace::ByteReader reader(bytes.View());
		Fields::Get get{reader};
		UnitFacts out;
		Fields::Each(get, out);
		KT1_CHECK(!reader.Failed() && reader.Left() == 0);
		KT1_CHECK(out.noCapture == in.noCapture && out.noReclaim == in.noReclaim && out.airborne == in.airborne);
		KT1_CHECK(out.exists && out.def == SITE && out.health == 30 && out.regenPerSecond == 2);
	}
}

KT1_CASE("SHARE-2-STORED-CARGO", "a captured carrier's stored aircraft die; cargo riding outside changes hands when it can be captured") {
	KT1_CHECK(KT1::Core::BuildSteps::CargoSurvivesCapture(true, false));
	KT1_CHECK(!KT1::Core::BuildSteps::CargoSurvivesCapture(true, true));    // stored aircraft, whatever their kind
	KT1_CHECK(!KT1::Core::BuildSteps::CargoSurvivesCapture(false, false));  // a commander aboard a transport
}

KT1_CASE("ECO-006-G", "a factory of rate 8 and its assistant of rate 4 build two units of work 400 at 0.03 a second; the assistant takes up the second at once and pays its own share") {
	Run r;
	auto defs = Defs();
	defs[BUILDER].buildSpeed = 4;
	defs[SITE].buildTime = 400;
	defs[SITE].metal = 60;
	defs[SITE].energy = 600;
	defs[VICTIM].factory = defs[VICTIM].builder = true;
	defs[VICTIM].buildSpeed = 8;
	r.walk.Init(16, 2, Active(), defs, {CAPTURE_COMMAND});
	r.world.Add(3, VICTIM, 0, 1, 100);
	r.walk.Apply(Change(Op::Existing, 1, NONE, BUILDER));
	r.walk.Apply(Change(Op::Existing, 3, NONE, VICTIM));
	r.world.guards[1] = {1, {3}};
	r.world.changed = [&r](const Input& in) {
		if (in.op == Op::Finished) r.world.building.erase(3);
		r.walk.Apply(in);
	};
	const auto Same = [](float a, float b) { return std::fabs(a - b) < 1e-4f; };
	int32_t step = 0;
	for (const int32_t made : {2, 4}) {
		r.world.Add(made, SITE, 0, 0, 4);
		r.world.building[3] = made;
		r.walk.Apply(Change(Op::Created, made, 3, SITE));
		int settles = 0;
		for (; r.world.units[made].beingBuilt && settles < 400; ++settles, step += 3) {
			const float before = r.world.units[made].progress;
			r.world.asked.clear();
			r.Step(step);
			const std::vector<float> asked = r.world.asked;
			if (before < 0.99f) {
				// builders in id order: the assistant's request, then the factory's; ten settles a second
				KT1_CHECK(asked.size() == 6);
				if (asked.size() != 6) return;
				KT1_CHECK(Same(asked[1], 0.06f) && Same(asked[2], 0.6f));
				KT1_CHECK(Same(asked[4], 0.12f) && Same(asked[5], 1.2f));
			}
			for (size_t i = 0; i + 2 < asked.size(); i += 3) r.walk.Grant(static_cast<uint32_t>(asked[i]), 1, step, r.world);
			if (before < 0.99f) KT1_CHECK(Same(r.world.units[made].progress - before, 0.003f));
		}
		KT1_CHECK(settles == 334 || settles == 335);   // 33.33 s of work; a factory's unit finishes one settle after its last payment
	}
}

// ECO-008 v4 cases H, I, J over fixture SF-ECO-8: reclaim_rate_factor 3, builder build_rate 8 (24 mass per second),
// a wreck of 120 mass, no energy, multiplier 1, 10 settles (ticks) per second. The wreck's value and rate come from its
// full values (`maxima`); `left` is the share still there. Tolerances: mass 24 x one tick, times one tick.
// Source behind the text: the original's Prop.lua GetReclaimCosts (time from MaxMassReclaim / build rate, not from what is left)
// and UpdateReclaimLeft (left clamped to the health share).
namespace {

struct Eco8: Run {
	Eco8() {
		Values v = Active();
		v.reclaimFactor = 3;
		std::vector<DefFacts> d = Defs();
		d[BUILDER].buildSpeed = 8;
		walk.Init(16, 2, v, d, {CAPTURE_COMMAND});     // a fresh walk: the fixture of this requirement
		walk.Apply(Change(Op::Existing, 1, NONE, BUILDER));
	}
	int32_t settles = 0;
	// one tick of the builder's reclaim step on wreck 5 (what the gadget does each settle)
	void Tick() {
		walk.Apply(Change(Op::FeatureStep, 1, 5));
		Step(3 * settles++);
	}
	bool Gone() const { return world.features.count(5) == 0; }
};

} // namespace

KT1_CASE("ECO-008-H", "v4 a 120-mass wreck at half its maximum health goes at the rate of the full value: 24 a second, gone at 2.5 s with 60 gained") {
	Eco8 r;
	r.world.features[5] = {true, false, {60, 0}, {120, 0}};     // left 60 of a full 120
	r.Tick();
	KT1_CHECK(std::fabs(r.world.gained.m - 2.4f) < 1e-3f);       // 24 a second: 2.4 a tick, not 4.8
	while (r.settles < 23) r.Tick();
	KT1_CHECK(!r.Gone());                                         // not gone at 2.3 s
	while (r.settles < 26) r.Tick();
	KT1_CHECK(r.Gone());                                          // gone at 2.5 s, to within one tick
	KT1_CHECK(std::fabs(r.world.gained.m - 60.0f) < 0.01f);
}

KT1_CASE("ECO-008-I", "v4 a builder paused from 1 s to 3 s gains nothing then: 24 by 1 s, 24 at 3 s, wreck gone at 7 s with 120 (R5)") {
	Eco8 r;
	r.world.features[5] = {true, false, {120, 0}, {120, 0}};
	while (r.settles < 10) r.Tick();                              // t = 0 .. 1 s
	KT1_CHECK(std::fabs(r.world.gained.m - 24.0f) < 0.05f);
	r.world.pausedUnit = 1;
	while (r.settles < 30) r.Tick();                              // t = 1 .. 3 s
	KT1_CHECK(std::fabs(r.world.gained.m - 24.0f) < 0.05f);
	KT1_CHECK(!r.Gone());
	r.world.pausedUnit = NONE;
	while (r.settles < 68) r.Tick();
	KT1_CHECK(!r.Gone());                                         // 6.8 s
	while (r.settles < 72) r.Tick();
	KT1_CHECK(r.Gone());                                          // 7 s, to within one tick
	KT1_CHECK(std::fabs(r.world.gained.m - 120.0f) < 0.05f);
}

KT1_CASE("ECO-008-J", "v4 a 0.5-mass wreck with no energy is gone after one tick with 0.5 gained (R1: at least one tick)") {
	Eco8 r;
	r.world.features[5] = {true, false, {0.5f, 0}, {0.5f, 0}};
	r.Tick();
	KT1_CHECK(r.Gone());
	KT1_CHECK(std::fabs(r.world.gained.m - 0.5f) < 1e-4f);
}
