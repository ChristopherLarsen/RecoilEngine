/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core cases for the busy-unit turn's actions (Core/Orders/TurnRun.h): patrol, guard, assist, follow, reach and walk,
// against a fake world that logs every order given.

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Orders/DefFacts.h"
#include "Game/KT1/Core/Orders/OrdersConfig.h"
#include "Game/KT1/Core/Orders/PatrolWork.h"
#include "Game/KT1/Core/Orders/TurnRun.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Orders;
using KT1::Core::Rate;

namespace {

constexpr int32_t DEF_TANK = 1;      // armed
constexpr int32_t DEF_BUILDER = 2;   // builds and repairs
constexpr int32_t DEF_FACTORY = 3;
constexpr int32_t DEF_ESCORT = 4;      // pointer-only
constexpr int32_t MAX_UNITS = 1000;

float Cos(float a) { return std::cos(a); }
float Sin(float a) { return std::sin(a); }
float Atan2(float y, float x) { return std::atan2(y, x); }

class World: public ActPort {
public:
	std::map<UnitId, UnitView> units;
	std::map<UnitId, std::vector<OrderView>> queues;
	std::map<UnitId, UnitId> building;
	std::vector<std::string> log;
	uint32_t nextTag = 100;
	bool shield = false;
	PatrolArea area;
	UnitId reclaiming = NO_UNIT;
	UnitId radarOnly = NO_UNIT;
	PatrolArea WorkArea(UnitId) override { return area; }
	bool BeingReclaimed(UnitId unit) override { return unit == reclaiming; }
	bool dropInserts = false;       // simulate an accepted order disappearing immediately
	bool refuse = false;             // inserts are refused
	bool energyEmpty = false;
	float massShare = 1;
	float energyShare = 1;
	std::vector<int32_t> wreckIds;
	std::map<int32_t, std::pair<float, float>> yields;   // mass, energy; unset: a wreck gives mass, anything else energy
	std::map<int32_t, std::pair<float, float>> features;

	bool Unit(UnitId u, UnitView& out) override {
		const auto it = units.find(u);
		if (it == units.end())
			return false;
		out = it->second;
		return true;
	}
	void InCylinder(float x, float z, float r, std::vector<UnitId>& out) override {
		out.clear();
		for (const auto& [id, v]: units) {
			if ((v.x - x) * (v.x - x) + (v.z - z) * (v.z - z) <= r * r)
				out.push_back(id);
		}
	}
	bool Seen(int32_t, UnitId u) override { return u != radarOnly; }
	bool Blip(int32_t, UnitId) override { return true; }
	std::map<UnitId, int32_t> lanes;   // DS-000051: an enemy's target-priority lane; unset: 0
	int32_t TargetLane(UnitId, UnitId e) override { const auto it = lanes.find(e); return it == lanes.end() ? 0 : it->second; }
	UnitId Building(UnitId u) override { return building.count(u) ? building[u] : NO_UNIT; }
	void Queue(UnitId u, int32_t max, std::vector<OrderView>& out) override {
		out = queues[u];
		if (static_cast<int32_t>(out.size()) > max)
			out.resize(max);
	}
	bool Feature(int32_t f, float& x, float& z, float& radius) override {
		const auto it = features.find(f);
		if (it == features.end())
			return false;
		x = it->second.first;
		z = it->second.second;
		radius = 8;
		return true;
	}
	bool EnergyEmpty(UnitId) override { return energyEmpty; }
	float MassShare(UnitId) override { return massShare; }
	float EnergyShare(UnitId) override { return energyEmpty ? 0.0f : energyShare; }
	bool IsWreck(int32_t f) const { return std::find(wreckIds.begin(), wreckIds.end(), f) != wreckIds.end(); }
	void FeatureYield(int32_t f, float& mass, float& energy) override {
		if (const auto y = yields.find(f); y != yields.end()) { mass = y->second.first; energy = y->second.second; return; }
		mass = IsWreck(f) ? 100.0f : 0.0f;
		energy = IsWreck(f) ? 0.0f : 50.0f;
	}
	void Reclaimable(float, float, float, std::vector<int32_t>& out) override {
		out.clear();
		for (const auto& [id, at]: features)
			out.push_back(id);
	}
	float GroundHeight(float, float) override { return 0; }
	bool CanStand(int32_t, float, float, float) override { return true; }
	bool ShieldHasRoom(UnitId) override { return shield; }
	bool SiteOrUpgrade(UnitId u) override { return u == upgrading; }
	UnitId upgrading = NO_UNIT;
	bool Ring(UnitId, RingView&) override { return false; }
	void SetRingSettled(UnitId, bool) override {}
	void StartAMove(UnitId u, uint32_t tag, float, float, float) override {
		log.push_back("amove " + std::to_string(u) + " " + std::to_string(tag));
	}
	void Hold(UnitId u) override { log.push_back("hold " + std::to_string(u)); }
	void Remove(UnitId u, std::span<const uint32_t> tags) override {
		std::string line = "remove " + std::to_string(u);
		for (const uint32_t tag: tags) {
			line += " " + std::to_string(tag);
			auto& q = queues[u];
			q.erase(std::remove_if(q.begin(), q.end(), [&](const OrderView& c) { return c.tag == tag; }), q.end());
		}
		log.push_back(line);
	}
	bool Insert(UnitId u, const StepOrderSpec& s, uint32_t& tag) override {
		log.push_back("insert " + std::to_string(u) + " " + CommandKindName(s.kind) + " "
		              + std::to_string(static_cast<int>(s.params[0])));
		if (refuse)
			return false;
		OrderView v;
		v.kind = s.kind;
		v.internal = true;
		v.tag = tag = nextTag++;
		v.numParams = s.numParams;
		std::copy_n(s.params, s.numParams, v.params.begin());
		if (!dropInserts) queues[u].insert(queues[u].begin(), v);
		return true;
	}
};

OrderView Order(CommandKind kind, uint32_t tag, float param, bool internal = false) {
	OrderView v;
	v.kind = kind;
	v.tag = tag;
	v.internal = internal;
	v.numParams = 1;
	v.params[0] = param;
	return v;
}

struct Rig {
	State state;
	World world;
	ActParams params;
	ActScratch scratch;

	explicit Rig(int steps) {
		Rate::SetStepsPerSecond(steps);
		OrdersConfig config;
		state.Init(MAX_UNITS, DEF_ESCORT, 4096, 4096, config);
		state.defs.assign(DEF_ESCORT + 1, DefFacts{});
		DefFacts& tank = state.defs[DEF_TANK];
		tank.reach = 300;
		tank.vision = 300;
		DefFacts& builder = state.defs[DEF_BUILDER];
		builder.vision = 300;
		builder.buildReach = 80;
		builder.speed = 60;
		builder.Set(DefFlag::Repairs, true);
		builder.Set(DefFlag::Assists, true);
		builder.Set(DefFlag::Reclaims, true);
		state.defs[DEF_FACTORY].Set(DefFlag::FactoryOrPlant, true);
		DefFacts& escort = state.defs[DEF_ESCORT];
		escort.reach = 300;              // the pointer's range: not reach, and PointerOnly is never armed
		escort.escortHalt = 228;
		escort.vision = 300;
		escort.Set(DefFlag::PointerOnly, true);
		params = MakeActParams(config, MAX_UNITS, {Cos, Sin, Atan2});
		params.patrolDelay = 0;   // a chosen job starts at once; ORD-ACT-PATROL-PENDING covers the delay
	}
	void Put(UnitId id, int32_t def, int32_t ally, float x, float z, float health = 100) {
		UnitView v;
		v.defId = def;
		v.ally = ally;
		v.x = x;
		v.z = z;
		v.radius = 16;
		v.health = health;
		v.maxHealth = 100;
		world.units[id] = v;
		state.Track(id, def);
	}
	Actor At(Step now) { return {state, world, params, scratch, now}; }
	const OwnStep& Own(UnitId u) { return state.own[state.SlotOf(u)]; }
};

} // namespace

KT1_RATE_CASE("ORD-ACT-PATROL", "a patrol engages the nearest seen enemy; on hold fire a builder repairs instead") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_TANK, 0, 100, 100);
	rig.Put(5, DEF_TANK, 1, 300, 100);
	rig.Put(4, DEF_TANK, 1, 200, 100);
	rig.world.queues[1] = {Order(CommandKind::Patrol, 7, 0)};
	Actor a = rig.At(0);
	CheckPatrol(a, 1);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK_EQ(rig.world.log[0], std::string("insert 1 attack 4"));
	KT1_CHECK_EQ(rig.Own(1).target, 4);
	// the step in front is the family's own: nothing more
	CheckPatrol(a, 1);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	rig.Put(2, DEF_BUILDER, 0, 100, 100);
	rig.Put(3, DEF_TANK, 0, 150, 100, 50);
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 repair 3"));
}

KT1_RATE_CASE("ORD-ACT-NO-RUSH", "DS-000268: a patrol and a guard pass over enemies outside the no-rush circle, and take them when it is over") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_TANK, 0, 100, 100);
	rig.Put(4, DEF_TANK, 1, 200, 100);
	rig.world.queues[1] = {Order(CommandKind::Patrol, 7, 0)};
	rig.world.area = {50, 100, 149};
	Actor a = rig.At(0);
	CheckPatrol(a, 1);
	KT1_CHECK(rig.world.log.empty());
	rig.world.area = {};
	CheckPatrol(a, 1);
	KT1_CHECK(!rig.world.log.empty() && rig.world.log.back() == "insert 1 attack 4");

	Rig guard(testCase.StepsPerSecond());
	guard.Put(1, DEF_TANK, 0, 100, 100);
	guard.Put(2, DEF_TANK, 0, 120, 100);
	guard.Put(4, DEF_TANK, 1, 200, 100);
	guard.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	guard.world.area = {50, 100, 149};
	Actor g = guard.At(0);
	CheckGuard(g, 1, 2, 7);
	for (const std::string& line : guard.world.log) KT1_CHECK(line.find("attack") == std::string::npos);
	guard.world.area.radius = 150;            // it stands on the edge
	CheckGuard(g, 1, 2, 7);
	KT1_CHECK(!guard.world.log.empty() && guard.world.log.back() == "insert 1 attack 4");
}

KT1_RATE_CASE("ORD-ACT-PATROL-RETURN", "a periodic patrol scan cannot restart a detour outside the route limit") {
	Rig rig(testCase.StepsPerSecond());
	OrdersConfig config;
	config.patrol.pursuit_limit_mu = 10;
	rig.params = MakeActParams(config, MAX_UNITS, {Cos, Sin, Atan2});
	rig.params.patrolDelay = 0;   // a chosen job starts at once; ORD-ACT-PATROL-PENDING covers the delay
	auto left = Order(CommandKind::Patrol, 1, 100);
	auto right = Order(CommandKind::Patrol, 2, 300);
	left.numParams = right.numParams = 3;
	left.params[2] = right.params[2] = 100;
	rig.world.queues[1] = {left, right};
	rig.Put(1, DEF_TANK, 0, 200, 181);
	rig.Put(4, DEF_TANK, 1, 220, 180);
	Actor a = rig.At(0);
	CheckPatrol(a, 1);
	KT1_CHECK(rig.world.log.empty());
	rig.world.units[1].z = 180;
	rig.world.units[4].z = 181;
	CheckPatrol(a, 1);
	KT1_CHECK(rig.world.log.empty());
	rig.world.units[4].z = 180;
	CheckPatrol(a, 1);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
}

KT1_RATE_CASE("ORD-ACT-PATROL-SCAN", "11-078 scan radius, radar-only contacts and route filtering precede distance") {
	Rig rig(testCase.StepsPerSecond());
	rig.params.pursuitLimit = 20;
	rig.state.defs[DEF_TANK].guardScan = 360;
	rig.Put(1, DEF_TANK, 0, 100, 100);
	rig.Put(2, DEF_TANK, 1, 100, 121);
	rig.Put(3, DEF_TANK, 1, 430, 100);
	rig.world.radarOnly = 3;
	auto start = Order(CommandKind::Patrol, 1, 100);
	auto end = Order(CommandKind::Patrol, 2, 440);
	start.numParams = end.numParams = 3;
	start.params[2] = end.params[2] = 100;
	rig.world.queues[1] = {start, end};
	Actor a = rig.At(0);
	CheckPatrol(a, 1);
	KT1_CHECK_EQ(rig.Own(1).target, 3);
}

KT1_RATE_CASE("ORD-ACT-PATROL-ELIGIBLE", "11-106 invalid nearby jobs cannot mask an eligible one on the no-rush boundary") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 140, 100);
	rig.world.area = {100, 100, 50};
	rig.world.massShare = 0.1f;
	rig.world.features[1] = {151, 100};
	rig.world.features[2] = {100, 150};
	rig.world.yields[1] = rig.world.yields[2] = {20.0f, 0.0f};   // rocks (mass): energy is full, so a tree would not qualify
	rig.Put(2, DEF_TANK, 1, 141, 100);
	rig.Put(3, DEF_TANK, 1, 142, 100);
	rig.Put(4, DEF_TANK, 1, 143, 100);
	rig.world.units[2].dead = true;
	rig.world.units[3].airborne = true;
	rig.world.units[4].reclaimable = false;
	Actor a = rig.At(0);
	CheckPatrol(a, 1);
	KT1_CHECK_EQ(rig.Own(1).target, MAX_UNITS + 2);
}

KT1_RATE_CASE("ORD-ACT-PATROL-RANK", "11-106 compare weighted squared distance across reclaim and repair jobs") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_TANK, 0, 120, 100, 40);
	rig.Put(3, DEF_TANK, 1, 135, 100);
	Actor a = rig.At(0);
	CheckPatrol(a, 1);
	KT1_CHECK_EQ(rig.Own(1).target, 3); // 35^2 * 0.5 < 20^2 * 2
}

KT1_RATE_CASE("ORD-ACT-PATROL-REPAIR", "11-128 skip allies being reclaimed and keep the patrol queued behind the repair") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_TANK, 0, 120, 100, 40);
	rig.Put(3, DEF_TANK, 0, 130, 100, 50);
	rig.world.queues[1] = {Order(CommandKind::Patrol, 1, 120)};
	rig.world.reclaiming = 2;
	Actor a = rig.At(0);
	CheckPatrol(a, 1);
	KT1_CHECK_EQ(rig.Own(1).target, 3);
	KT1_CHECK(rig.world.queues[1].size() == 2 && rig.world.queues[1][1].kind == CommandKind::Patrol);
}

KT1_RATE_CASE("ORD-ACT-PATROL-RECLAIM", "a patrolling builder reclaims the nearest map object only with no energy and a full store") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(2, DEF_BUILDER, 0, 100, 100);
	rig.world.queues[2] = {Order(CommandKind::Patrol, 7, 0)};
	rig.world.features[6] = {200, 100};
	rig.world.features[9] = {130, 100};
	Actor a = rig.At(0);
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(0));
	rig.world.energyEmpty = true;
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK_EQ(rig.world.log[0], std::string("insert 2 reclaim 1009"));
	KT1_CHECK(rig.Own(2).kind == OwnKind::Reclaim);
}

KT1_RATE_CASE("ORD-ACT-PATROL-WALK-ROUND", "a patrolling builder on its walk round to its own reclaim takes no other work; with that step gone it looks again") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(2, DEF_BUILDER, 0, 100, 100);
	rig.world.queues[2] = {Order(CommandKind::Move, 20, 90, true), Order(CommandKind::Move, 21, 95, true),
	                       Order(CommandKind::Reclaim, 22, 1009, true), Order(CommandKind::Patrol, 7, 0)};
	rig.world.features[6] = {140, 100};
	rig.world.features[9] = {200, 100};
	rig.world.energyEmpty = true;
	const KT1::Core::DenseIndex::Slot slot = rig.state.SlotOf(2);
	rig.state.own[slot] = {22, OwnKind::Reclaim, 1009};
	ReachWalk& walk = rig.state.walk[slot];
	walk.active = true;
	walk.count = 2;
	walk.tags[0] = 20;
	walk.tags[1] = 21;
	Actor a = rig.At(0);
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(0));
	KT1_CHECK_EQ(rig.Own(2).tag, 22u);
	rig.world.queues[2] = {Order(CommandKind::Patrol, 7, 0)};
	rig.state.own[slot] = {};
	walk = ReachWalk{};
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1006"));
}

KT1_RATE_CASE("ORD-ACT-PATROL-LEG-SET", "DS-000120: a map object chosen on this leg is not chosen again on it; a new leg starts the set again") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(2, DEF_BUILDER, 0, 100, 100);
	auto leg = Order(CommandKind::Patrol, 7, 0);
	leg.numParams = 3;
	rig.world.queues[2] = {leg};
	rig.world.features[6] = {200, 100};
	rig.world.features[9] = {130, 100};
	rig.world.energyEmpty = true;
	rig.world.dropInserts = true;   // the reclaim was cut short
	Actor a = rig.At(0);
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1009"));
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1006"));
	leg.params[0] = 300;
	rig.world.queues[2] = {leg};
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1009"));
}

KT1_RATE_CASE("ORD-ACT-PATROL-LEG-BOX", "DS-000085: the work is looked for in the box of the current leg, beyond the unit's own scan radius") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(2, DEF_BUILDER, 0, 0, 0);
	auto start = Order(CommandKind::Patrol, 7, 0);
	auto end = Order(CommandKind::Patrol, 8, 1000);
	start.numParams = end.numParams = 3;
	start.params[2] = end.params[2] = 0;
	rig.world.queues[2] = {end, start};   // the leg runs from `start` (last) to `end` (front)
	rig.world.features[6] = {1250, 250};  // in the box's corner (the leg's reach past its end and to its side), out of a rounded route
	rig.world.features[9] = {500, 400};   // off the leg
	rig.world.energyEmpty = true;
	Actor a = rig.At(0);
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK_EQ(rig.world.log[0], std::string("insert 2 reclaim 1006"));
}

KT1_RATE_CASE("ORD-ACT-FIGHT-LEG", "ORD-003 v3 R9: an engineer on an attack-move reclaims in the box from where it stood to the point, and its order stays") {
	Rig rig(testCase.StepsPerSecond());
	rig.state.defs[DEF_BUILDER].Set(DefFlag::Engineer, true);
	rig.state.defs[DEF_BUILDER].guardScan = 200;
	rig.Put(2, DEF_BUILDER, 0, 1000, 0);
	auto fight = Order(CommandKind::Fight, 7, 2000);
	fight.numParams = 3;
	rig.world.queues[2] = {fight};
	rig.world.features[6] = {1900, 150};   // far ahead, beside the leg
	rig.world.features[8] = {700, 0};      // behind where the leg began, past the scan radius
	rig.world.features[9] = {1100, 250};   // too far to the side
	rig.world.wreckIds = {6, 8, 9};
	rig.world.massShare = 0.5f;
	Actor a = rig.At(0);
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1006"));
	KT1_CHECK(rig.world.queues[2].size() == 2 && rig.world.queues[2][1].tag == 7u);
	// the leg keeps its start while the engineer moves; the object once chosen is not chosen again
	rig.world.queues[2] = {fight};
	rig.state.own[rig.state.SlotOf(2)] = {};
	rig.world.units[2].x = 700;
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	// a new attack-move begins a new leg where the engineer stands
	fight.tag = 8;
	rig.world.queues[2] = {fight};
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1008"));
}

KT1_RATE_CASE("ORD-ACT-PATROL-NO-SWEEP", "DS-000246: a builder that a wreck has led off the route takes the next one in the box of the leg, not the nearest one outside it") {
	Rig rig(testCase.StepsPerSecond());
	rig.state.defs[DEF_BUILDER].guardScan = 208;
	rig.Put(2, DEF_BUILDER, 0, 400, 180);   // beside the route, farther from it than its build reach
	auto start = Order(CommandKind::Patrol, 7, 0);
	auto end = Order(CommandKind::Patrol, 8, 800);
	start.numParams = end.numParams = 3;
	start.params[2] = end.params[2] = 0;
	rig.world.queues[2] = {end, start};
	rig.world.features[6] = {400, 300};     // within its own scan radius, off the route
	rig.world.features[9] = {250, 190};     // farther from it, in the box of the leg
	rig.world.wreckIds = {6, 9};
	rig.world.massShare = 0.2f;
	Actor a = rig.At(0);
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1009"));
	rig.world.queues[2] = {end, start};
	rig.state.own[rig.state.SlotOf(2)] = {};
	rig.world.features.erase(9);
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));   // nothing in the box: it goes on with the route
}

KT1_RATE_CASE("ORD-ACT-REACH-OFF-ROUTE", "DS-000246: on patrol a wreck with no working spot near the route is dropped; an ordered reclaim of it walks there") {
	const int steps = testCase.StepsPerSecond();
	for (const bool patrol: {true, false}) {
		Rig rig(steps);
		rig.state.defs[DEF_BUILDER].guardScan = 208;
		rig.Put(2, DEF_BUILDER, 0, 400, 340);
		auto start = Order(CommandKind::Patrol, 7, 0);
		auto end = Order(CommandKind::Patrol, 8, 800);
		start.numParams = end.numParams = 3;
		start.params[2] = end.params[2] = 0;
		rig.world.queues[2] = {Order(CommandKind::Reclaim, 30, 1006, patrol)};
		if (patrol) {
			rig.world.queues[2].push_back(end);
			rig.world.queues[2].push_back(start);
		}
		rig.world.features[6] = {400, 460};
		rig.world.wreckIds = {6};
		rig.world.massShare = 0.2f;
		Actor first = rig.At(0);
		CheckReach(first, 2, CommandKind::Reclaim, 1006);
		KT1_CHECK(rig.world.log.empty());   // the first look only records
		Actor later = rig.At(steps);
		CheckReach(later, 2, CommandKind::Reclaim, 1006);
		KT1_CHECK_EQ(rig.state.walk[rig.state.SlotOf(2)].active, !patrol);
		KT1_CHECK(!rig.world.log.empty());
		if (patrol && !rig.world.log.empty())
			KT1_CHECK_EQ(rig.world.log.back(), std::string("remove 2 30"));
	}
}

KT1_RATE_CASE("ORD-ACT-PATROL-PENDING", "DS-000245: a job chosen on patrol starts one check later; only a unit that will reclaim stands still until then") {
	Rig rig(testCase.StepsPerSecond());
	rig.params.patrolDelay = Rate::Every(OrdersConfig{}.patrol.patrol_check_s);
	const Step delay = rig.params.patrolDelay;
	KT1_CHECK(delay > 1);
	rig.Put(2, DEF_BUILDER, 0, 100, 100);
	const auto slot = rig.state.SlotOf(2);
	rig.world.queues[2] = {Order(CommandKind::Patrol, 7, 0)};
	rig.world.features[9] = {130, 100};
	rig.world.features[6] = {200, 100};
	rig.world.energyEmpty = true;
	Actor first = rig.At(10);
	CheckPatrol(first, 2);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK_EQ(rig.world.log.back(), std::string("hold 2"));
	KT1_CHECK(rig.state.pending[slot].active && rig.state.pending[slot].param == 1009);
	KT1_CHECK_EQ(rig.state.nextCheck[slot], 10 + delay);
	KT1_CHECK(rig.Own(2).kind == OwnKind::None);
	Actor start = rig.At(10 + delay);
	CheckPatrol(start, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1009"));
	KT1_CHECK(!rig.state.pending[slot].active && rig.Own(2).kind == OwnKind::Reclaim);

	// the job has ended: the same check chooses the next one. Its target goes before the start: a fresh choice at once
	rig.world.queues[2] = {Order(CommandKind::Patrol, 7, 0)};
	rig.state.own[slot] = {};
	rig.world.features.erase(9);
	Actor next = rig.At(100);
	CheckPatrol(next, 2);
	KT1_CHECK_EQ(rig.state.pending[slot].param, 1006);
	rig.world.features.erase(6);
	rig.world.features[5] = {150, 100};
	Actor gone = rig.At(100 + delay);
	CheckPatrol(gone, 2);
	KT1_CHECK_EQ(rig.state.pending[slot].param, 1005);
	KT1_CHECK_EQ(rig.state.nextCheck[slot], 100 + 2 * delay);

	// a repair waits as well, but the unit walks on
	rig.world.features.clear();
	rig.world.energyEmpty = false;
	rig.state.pending[slot] = {};
	rig.world.log.clear();
	rig.Put(3, DEF_TANK, 0, 150, 100, 50);
	Actor repair = rig.At(200);
	CheckPatrol(repair, 2);
	KT1_CHECK(rig.world.log.empty());
	KT1_CHECK(rig.state.pending[slot].active && rig.state.pending[slot].kind == CommandKind::Repair);
	Actor go = rig.At(200 + delay);
	CheckPatrol(go, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 repair 3"));
}

KT1_RATE_CASE("ORD-ACT-PATROL-GATE", "below the mass gate the wreck is reclaimed and nothing is repaired; above it the other way") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(2, DEF_BUILDER, 0, 100, 100);
	rig.Put(3, DEF_TANK, 0, 120, 100, 50);
	rig.world.queues[2] = {Order(CommandKind::Patrol, 7, 0)};
	rig.world.features[6] = {200, 100};
	rig.world.wreckIds = {6};
	rig.world.massShare = 0.2f;
	Actor a = rig.At(0);
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK_EQ(rig.world.log[0], std::string("insert 2 reclaim 1006"));
	rig.state.own[rig.state.SlotOf(2)] = {};
	rig.world.massShare = 1;
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 repair 3"));
}

KT1_RATE_CASE("ORD-ACT-PATROL-V6", "ORD-004 v6: both jobs at the mass gate, the energy gate, enemies at any mass, no neutral") {
	Rig rig(testCase.StepsPerSecond());
	rig.params.massGate = 0.77f;   // the configured repair/sweep gate under test; the reclaim near-full share is fixed at 0.75
	rig.params.energyGate = 0.705f;
	rig.Put(2, DEF_BUILDER, 0, 100, 100);
	rig.Put(3, DEF_TANK, 0, 120, 100, 50);
	rig.world.queues[2] = {Order(CommandKind::Patrol, 7, 0)};
	rig.world.features[6] = {200, 100};
	rig.world.wreckIds = {6};
	Actor a = rig.At(0);
	const auto Fresh = [&]() { rig.state.own[rig.state.SlotOf(2)] = {}; rig.world.log.clear(); };
	// at the gate (0.77) the nearer job, the repair, is taken; the wreck is allowed too
	rig.world.massShare = 0.77f;
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 repair 3"));
	KT1_CHECK(PatrolWorkFor(0.77f, 1, false, 0.77f, 0.705f).wrecks);
	KT1_CHECK(!PatrolWorkFor(0.78f, 1, false, 0.77f, 0.705f).wrecks);
	KT1_CHECK(!PatrolWorkFor(0.76f, 1, false, 0.77f, 0.705f).repair);
	// energy at 0.70: no repair; the wreck below the gate is still reclaimed
	Fresh();
	rig.world.energyShare = 0.70f;
	rig.world.massShare = 0.5f;
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1006"));
	// energy at 0.71 (open: the build repairs) and mass full: the repair
	Fresh();
	rig.world.energyShare = 0.71f;
	rig.world.massShare = 1;
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 repair 3"));
	// a standing enemy is reclaimed with the mass store full; a neutral one is not
	rig.world.units.erase(3);
	rig.world.features.clear();
	rig.Put(5, DEF_TANK, 1, 140, 100);
	rig.world.units[5].neutral = true;
	Fresh();
	CheckPatrol(a, 2);
	KT1_CHECK(rig.world.log.empty());
	rig.world.units[5].neutral = false;
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 5"));
	// a rock below the gate is reclaimed, not above it
	rig.world.units.erase(5);
	rig.world.features[9] = {130, 100};
	rig.world.yields[9] = {20.0f, 0.0f};
	Fresh();
	rig.world.massShare = 0.9f;
	CheckPatrol(a, 2);
	KT1_CHECK(rig.world.log.empty());
	rig.world.massShare = 0.5f;
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1009"));
}

KT1_RATE_CASE("ORD-ACT-PATROL-TREE-ENERGY", "L20174 parity: mass store full, energy store with room: a tree (energy) is reclaimed, a wreck (mass) is not") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(2, DEF_BUILDER, 0, 100, 100);
	rig.world.queues[2] = {Order(CommandKind::Patrol, 7, 0)};
	rig.world.features[6] = {120, 100};   // a wreck, nearer
	rig.world.wreckIds = {6};
	rig.world.features[9] = {150, 100};   // a tree
	rig.world.massShare = 1;
	rig.world.energyShare = 0.12f;
	Actor a = rig.At(0);
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK_EQ(rig.world.log[0], std::string("insert 2 reclaim 1009"));
	// both stores near full: neither
	rig.state.own[rig.state.SlotOf(2)] = {};
	rig.world.log.clear();
	rig.world.energyShare = 0.9f;
	CheckPatrol(a, 2);
	KT1_CHECK(rig.world.log.empty());
	KT1_CHECK(WorthReclaiming(PatrolWorkFor(0.5f, 0.5f, false, 0.77f, 0.705f), 0, 0));    // both roomy: anything
	KT1_CHECK(!WorthReclaiming(PatrolWorkFor(0.5f, 0.9f, false, 0.77f, 0.705f), 0, 40));  // only energy, energy near full
	KT1_CHECK(WorthReclaiming(PatrolWorkFor(0.5f, 0.9f, false, 0.77f, 0.705f), 60, 0));   // mass with mass room
}

KT1_RATE_CASE("ORD-ACT-PATROL-RECLAIM-STORES", "L20174 brief: tree 1 mass / 11.33 energy, wreck 60 mass; each store level picks the right features") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(2, DEF_BUILDER, 0, 100, 100);
	const auto Reset = [&]() {
		rig.world.queues[2] = {Order(CommandKind::Patrol, 7, 0)};
		rig.world.features.clear();
		rig.world.features[6] = {120, 100};   // the wreck, nearer
		rig.world.features[9] = {150, 100};   // the tree
		rig.state.own[rig.state.SlotOf(2)] = {};
		rig.state.picks[rig.state.SlotOf(2)] = {};
		rig.world.log.clear();
	};
	rig.world.wreckIds = {6};
	rig.world.yields[6] = {60.0f, 0.0f};
	rig.world.yields[9] = {1.0f, 11.33f};
	Actor a = rig.At(0);
	// mass full, energy 12%: the tree, not the wreck
	Reset();
	rig.world.massShare = 1; rig.world.energyShare = 0.12f;
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK_EQ(rig.world.log[0], std::string("insert 2 reclaim 1009"));
	// both stores full: neither
	Reset();
	rig.world.massShare = 1; rig.world.energyShare = 1;
	CheckPatrol(a, 2);
	KT1_CHECK(rig.world.log.empty());
	// both stores low: the nearer wreck, then the tree, then the patrol resumes with nothing left
	Reset();
	rig.world.massShare = 0.1f; rig.world.energyShare = 0.1f;
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1006"));
	rig.world.features.erase(6);
	rig.world.queues[2] = {Order(CommandKind::Patrol, 7, 0)};
	rig.state.own[rig.state.SlotOf(2)] = {};
	rig.world.log.clear();
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1009"));
	rig.world.features.erase(9);
	rig.world.queues[2] = {Order(CommandKind::Patrol, 7, 0)};
	rig.state.own[rig.state.SlotOf(2)] = {};
	rig.world.log.clear();
	CheckPatrol(a, 2);
	KT1_CHECK(rig.world.log.empty());
	KT1_CHECK_EQ(rig.world.queues[2].size(), size_t(1));
	KT1_CHECK(rig.world.queues[2][0].kind == CommandKind::Patrol);
}

KT1_RATE_CASE("ORD-PATROL-NEAR-FULL-PER-RESOURCE", "near-full is per store and the same for both: above 0.75 of storage (parity, owner 2026-12-18)") {
	// energy alone (mass full): an energy-only tree qualifies at 0.75, not at 0.76
	KT1_CHECK(WorthReclaiming(PatrolWorkFor(1, 0.75f, false, 0.75f, 0.705f), 0, 11.33f));
	KT1_CHECK(!WorthReclaiming(PatrolWorkFor(1, 0.76f, false, 0.75f, 0.705f), 0, 11.33f));
	KT1_CHECK(WorthReclaiming(PatrolWorkFor(1, 0, true, 0.75f, 0.705f), 0, 11.33f));   // empty energy store
	// mass alone (energy full): a mass-only wreck qualifies at 0.75, not at 0.76
	KT1_CHECK(WorthReclaiming(PatrolWorkFor(0.75f, 1, false, 0.75f, 0.705f), 60, 0));
	KT1_CHECK(!WorthReclaiming(PatrolWorkFor(0.76f, 1, false, 0.75f, 0.705f), 60, 0));
	// each store's room counts only for its own resource
	KT1_CHECK(!WorthReclaiming(PatrolWorkFor(0.5f, 1, false, 0.75f, 0.705f), 0, 11.33f));
	KT1_CHECK(!WorthReclaiming(PatrolWorkFor(1, 0.5f, false, 0.75f, 0.705f), 60, 0));
}

KT1_RATE_CASE("ORD-ACT-GUARD-GONE", "the guarded unit gone: the own step and the guard order are removed") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_TANK, 0, 100, 100);
	rig.world.queues[1] = {Order(CommandKind::Attack, 9, 5, true), Order(CommandKind::Guard, 7, 2)};
	rig.state.own[rig.state.SlotOf(1)] = {9, OwnKind::Attack, 5};
	Actor a = rig.At(0);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(2));
	KT1_CHECK_EQ(rig.world.log[0], std::string("remove 1 9"));
	KT1_CHECK_EQ(rig.world.log[1], std::string("remove 1 7"));
}

KT1_RATE_CASE("ORD-ACT-GUARD-LEASH", "a guard chasing past its return radius drops the target; inside it keeps the chase") {
	Rig rig(testCase.StepsPerSecond());
	rig.state.defs[DEF_TANK].guardReturn = 300;
	rig.Put(1, DEF_TANK, 0, 100, 100);
	rig.Put(2, DEF_TANK, 0, 300, 100);    // 200 from the guard: inside
	rig.world.queues[1] = {Order(CommandKind::Attack, 9, 5, true), Order(CommandKind::Guard, 7, 2)};
	rig.state.own[rig.state.SlotOf(1)] = {9, OwnKind::Attack, 5};
	Actor a = rig.At(0);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.world.log.empty());
	rig.world.units[2].x = 500;           // 400 from the guard: past the leash
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(!rig.world.log.empty());
	KT1_CHECK_EQ(rig.world.log[0], std::string("remove 1 9"));
	KT1_CHECK(rig.Own(1).kind != OwnKind::Attack);
	KT1_CHECK(BeyondLeash(51, 50) && !BeyondLeash(50, 50) && !BeyondLeash(1000, 0));
}

KT1_RATE_CASE("ORD-ACT-GUARD-REPAIR", "a builder repairs the damaged guarded unit and notes it") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_TANK, 0, 120, 100, 40);
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	Actor a = rig.At(0);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 1 repair 2"));
	KT1_CHECK_EQ(rig.state.guardRepair[rig.state.SlotOf(1)], 2);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Repair);
}

KT1_RATE_CASE("ORD-ACT-GUARD-NATIVE-REPAIR", "an engine repair of the guarded builder is adopted once, then released for its site") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_BUILDER, 0, 120, 100, 40);
	rig.Put(3, DEF_TANK, 0, 140, 100);
	rig.world.queues[1] = {Order(CommandKind::Repair, 8, 2, true), Order(CommandKind::Guard, 7, 2)};
	Actor a = rig.At(0);
	const auto slot = rig.state.SlotOf(1);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(2));
	KT1_CHECK(rig.Own(1).kind == OwnKind::Repair && rig.Own(1).tag == 8u);
	KT1_CHECK_EQ(rig.state.guardRepair[slot], 2);
	rig.world.units[3].beingBuilt = true;
	rig.world.units[3].build = 0.25f;
	rig.world.building[2] = 3;
	rig.world.queues[2] = {Order(CommandKind::Build, 9, 140)};
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Assist && rig.Own(1).target == 3);
	KT1_CHECK_EQ(rig.state.guardRepair[slot], NO_UNIT);
	KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(2));
	KT1_CHECK_EQ(rig.world.queues[1].back().tag, 7u);
}

KT1_RATE_CASE("ORD-ACT-GUARD-BUILD-FOCUS", "a guard helps the damaged builder's site, then resumes repair") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_BUILDER, 0, 120, 100, 40);
	rig.Put(3, DEF_TANK, 0, 140, 100);
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	Actor a = rig.At(0);
	const auto slot = rig.state.SlotOf(1);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Repair && rig.Own(1).target == 2);
	rig.world.units[3].beingBuilt = true;
	rig.world.units[3].build = 0.25f;
	rig.world.building[2] = 3;
	rig.world.queues[2] = {Order(CommandKind::Build, 9, 140)};
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Assist && rig.Own(1).target == 3);
	KT1_CHECK_EQ(rig.state.guardRepair[slot], NO_UNIT);
	KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(2));
	KT1_CHECK_EQ(rig.world.queues[1].back().tag, 7u);
	const auto tag = rig.Own(1).tag;
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.Own(1).tag, tag);
	rig.world.units[3].beingBuilt = false;
	rig.world.units[3].build = 1;
	rig.world.building.erase(2);
	rig.world.queues[2].clear();
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Repair && rig.Own(1).target == 2);
	KT1_CHECK_EQ(rig.state.guardRepair[slot], 2);
	KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(2));
}

KT1_RATE_CASE("ORD-ACT-GUARD-REPAIR-NEAR", "a repairing guard fixes the nearest damaged ally near its charge, not aircraft or units far off") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_TANK, 0, 120, 100);
	rig.Put(3, DEF_TANK, 0, 200, 100, 50);    // damaged, within guard.half (120) of the charge
	rig.Put(4, DEF_TANK, 0, 160, 100, 50);    // damaged and nearer, but in the air
	rig.world.units[4].airborne = true;
	rig.Put(5, DEF_TANK, 0, 600, 100, 50);    // damaged, out of range
	rig.Put(6, DEF_TANK, 1, 150, 100, 50);    // damaged enemy
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	Actor a = rig.At(0);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 1 repair 3"));
	KT1_CHECK_EQ(rig.state.guardRepair[rig.state.SlotOf(1)], 3);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Repair);
}

KT1_RATE_CASE("ORD-ACT-GUARD-REFUEL", "DS-000167: a repairing guard serves its landed aircraft while the tank is short") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_TANK, 0, 120, 100);
	rig.world.units[2].fuelShort = true;
	rig.world.units[2].airborne = true;
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	Actor a = rig.At(0);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.Own(1).kind != OwnKind::Repair);
	rig.world.units[2].airborne = false;
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 1 repair 2"));
}

KT1_RATE_CASE("ORD-ACT-GUARD-FOLLOWER", "DS-000168: an engineer's guard with nothing to do ends when an order waits behind it") {
	Rig rig(testCase.StepsPerSecond());
	rig.state.defs[DEF_BUILDER].Set(DefFlag::Engineer, true);
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_BUILDER, 0, 900, 100);
	rig.Put(3, DEF_TANK, 0, 100, 140);
	rig.Put(4, DEF_TANK, 0, 1500, 100, 40);
	const OrderView guard = Order(CommandKind::Guard, 7, 2), move = Order(CommandKind::Move, 8, 500);
	Actor a = rig.At(0);
	rig.world.queues[1] = {guard};
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Follow);       // nothing behind it: it follows on
	KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(2));
	rig.world.queues[1].push_back(move);
	rig.world.queues[2] = {Order(CommandKind::Repair, 9, 4)};
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Assist);       // work first
	KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(3));
	rig.world.queues[2].clear();
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(1));
	KT1_CHECK_EQ(rig.world.queues[1][0].tag, 8u);        // its follow or assist step and the guard are gone
	KT1_CHECK(rig.Own(1).kind == OwnKind::None);
	rig.world.queues[3] = {guard, move};
	CheckGuard(a, 3, 2, 7);
	KT1_CHECK(rig.world.queues[3].size() >= 2);          // not an engineer: it keeps the guard
}

// PARITY:faf-re CUnitGuardTask.cpp:505-517, 1140-1146
KT1_RATE_CASE("ORD-ACT-GUARD-SITE-DONE", "an engineer's guard of an upgrading structure ends with the upgrade; one of a finished structure stays") {
	Rig rig(testCase.StepsPerSecond());
	rig.state.defs[DEF_BUILDER].Set(DefFlag::Engineer, true);
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_TANK, 0, 130, 100);
	Actor a = rig.At(0);
	const auto kept = [&rig](uint32_t tag) {
		for (const OrderView& o : rig.world.queues[1])
			if (o.tag == tag) return true;
		return false;
	};
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	rig.world.upgrading = 2;
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(kept(7));                                  // the upgrade runs
	rig.world.upgrading = NO_UNIT;
	rig.world.queues[2] = {Order(CommandKind::Move, 5, 500)};
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(kept(7));                                  // it has an order of its own left
	rig.world.queues[2].clear();
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.world.queues[1].empty());              // the engineer is idle
	rig.world.queues[1] = {Order(CommandKind::Guard, 9, 2)};
	CheckGuard(a, 1, 2, 9);
	CheckGuard(a, 1, 2, 9);
	KT1_CHECK(kept(9));                                  // given on the finished structure: it stays
	rig.world.upgrading = 2;
	CheckGuard(a, 1, 2, 9);
	rig.world.upgrading = NO_UNIT;
	CheckGuard(a, 1, 2, 9);
	KT1_CHECK(kept(9));                                  // and helps a later upgrade without leaving
}

KT1_RATE_CASE("ORD-ACT-GUARD-SHIELD", "full health and room in the shield: the guard tops it up") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_TANK, 0, 120, 100);
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	rig.world.shield = true;
	Actor a = rig.At(0);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.state.guardShield[rig.state.SlotOf(1)], 2);
	KT1_CHECK_EQ(rig.state.shieldUnits.Size(), 1);
	rig.world.shield = false;
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.state.shieldUnits.Size(), 0);
	KT1_CHECK(rig.world.log.empty());   // at rest and near: no follow
}

KT1_RATE_CASE("ORD-ACT-FOLLOW", "a guard far from its unit follows, and replaces its own earlier step") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_TANK, 0, 100, 100);
	rig.Put(2, DEF_TANK, 0, 900, 100);
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	Actor a = rig.At(0);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK(rig.Own(1).kind == OwnKind::Follow);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.world.log[1], std::string("remove 1 100"));
	KT1_CHECK_EQ(rig.Own(1).tag, 101u);
}

KT1_RATE_CASE("ORD-ACT-ASSIST", "a guard of a builder takes its work through a chain, and drops it when the work changes") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_BUILDER, 0, 120, 100);
	rig.Put(3, DEF_BUILDER, 0, 140, 100);
	rig.Put(4, DEF_TANK, 0, 160, 100, 40);
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	rig.world.queues[2] = {Order(CommandKind::Guard, 8, 3)};
	rig.world.queues[3] = {Order(CommandKind::Repair, 9, 4)};
	Actor a = rig.At(0);
	const Task task = GuardTask(a, 1);
	KT1_CHECK(task.kind == WorkKind::Repair);
	KT1_CHECK_EQ(task.target, 4);
	KT1_CHECK_EQ(task.lead, 3);
	KT1_CHECK(CheckAssist(a, 1, 2));
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 1 repair 4"));
	KT1_CHECK(CheckAssist(a, 1, 2));
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));   // the step it has is the one wanted
	rig.world.queues[3].clear();
	KT1_CHECK(!CheckAssist(a, 1, 2));
	KT1_CHECK_EQ(rig.world.log.back(), std::string("remove 1 100"));
	KT1_CHECK(rig.Own(1).kind == OwnKind::None);
}

KT1_RATE_CASE("ORD-ACT-GUARD-TRANSFER", "11-075 a command chain ends when its leader changes sides") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_BUILDER, 0, 120, 100);
	rig.Put(3, DEF_FACTORY, 1, 140, 100);
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	rig.world.queues[2] = {Order(CommandKind::Guard, 8, 3)};
	Actor a = rig.At(0);
	KT1_CHECK(GuardTask(a, 1).kind == WorkKind::None);
	CheckGuard(a, 2, 3, 8);
	KT1_CHECK(rig.world.queues[2].empty());
}

KT1_RATE_CASE("ORD-ACT-ASSIST-LOOP", "guards that guard each other have no work") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_BUILDER, 0, 120, 100);
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	rig.world.queues[2] = {Order(CommandKind::Guard, 8, 1)};
	Actor a = rig.At(0);
	const Task task = GuardTask(a, 1);
	KT1_CHECK(task.kind == WorkKind::None);
	KT1_CHECK_EQ(task.lead, 2);
}

KT1_RATE_CASE("ORD-ACT-GUARD-ESCORT", "a pointer-only guard does not attack an enemy near the guarded unit: it follows; when the guarded unit dies the guard order goes (the halt is on again)") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_ESCORT, 0, 100, 100);
	rig.Put(2, DEF_TANK, 0, 900, 100);
	rig.Put(3, DEF_TANK, 1, 950, 100);   // an armed enemy within guard.half (120) of the guarded unit
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	Actor a = rig.At(0);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(!rig.state.defs[DEF_ESCORT].Armed());
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK(rig.world.log[0].find("insert 1 move ") == 0);   // Follow, no attack insert
	KT1_CHECK(rig.Own(1).kind == OwnKind::Follow);
	rig.world.units[2].dead = true;    // R6: the own step and the guard order are removed
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(3));
	KT1_CHECK_EQ(rig.world.log[1], std::string("remove 1 100"));
	KT1_CHECK_EQ(rig.world.log[2], std::string("remove 1 7"));
	KT1_CHECK(rig.world.queues[1].empty());
	// the halt is derived state (PointerOnly with a halt radius): with the guard off it is on again for an attack-move
	KT1_CHECK(rig.state.defs[DEF_ESCORT].Has(DefFlag::PointerOnly) && rig.state.defs[DEF_ESCORT].escortHalt > 0);
}

KT1_RATE_CASE("ORD-ACT-REACH", "a builder held out of reach walks round to a spot, and the walk ends in reach") {
	const int steps = testCase.StepsPerSecond();
	Rig rig(steps);
	rig.Put(1, DEF_BUILDER, 0, 100, 500);
	rig.Put(2, DEF_TANK, 0, 500, 500, 40);
	rig.world.queues[1] = {Order(CommandKind::Repair, 7, 2)};
	Actor start = rig.At(0);
	CheckReach(start, 1, CommandKind::Repair, 2);
	KT1_CHECK(rig.world.log.empty());   // the first look only records
	Actor later = rig.At(steps);        // one second without getting closer
	CheckReach(later, 1, CommandKind::Repair, 2);
	const size_t slot = rig.state.SlotOf(1);
	const ReachWalk walk = rig.state.walk[slot];
	KT1_CHECK(walk.active);
	KT1_CHECK_EQ(static_cast<size_t>(walk.count), rig.world.log.size());
	KT1_CHECK(walk.count >= 2);
	Actor during = rig.At(steps + 3);
	CheckWalk(during, 1);
	KT1_CHECK(rig.state.walk[slot].active);
	rig.world.units[1].x = 460;
	CheckWalk(during, 1);
	KT1_CHECK(!rig.state.walk[slot].active);
	KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(1));
}

KT1_RATE_CASE("ORD-ACT-WORK", "the attack-move starts before the reach work; the strip removes and notes the step") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_TANK, 0, 100, 100);
	TurnUnit unit;
	unit.unit = 1;
	unit.defId = DEF_TANK;
	std::vector<OrderView> q = {Order(CommandKind::Repair, 5, 2, true), Order(CommandKind::Fight, 7, 0)};
	SetTurnQueue(unit, q);
	rig.world.queues[1] = q;
	TurnWork work;
	work.unit = 1;
	work.startAMove = true;
	work.stripBelow = 1;
	Actor a = rig.At(12);
	RunTurnWork(a, unit, work);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(2));
	KT1_CHECK_EQ(rig.world.log[0], std::string("amove 1 5"));
	KT1_CHECK_EQ(rig.world.log[1], std::string("remove 1 5"));
	KT1_CHECK_EQ(rig.state.stripped[rig.state.SlotOf(1)], 12);
}

KT1_RATE_CASE("ORD-DS51-PATROL-PRIORITY", "DS-000051: patrol and guard engage by the weapon's target-priority lane, then the nearest") {
	// pure: the lower lane wins at any distance; within a lane the nearest; a lane < 0 is never taken
	BestEnemy b;
	b.Offer(4, 3, 100, true);
	b.Offer(5, 1, 400, true);
	b.Offer(6, -1, 1, true);
	KT1_CHECK_EQ(b.id, 5);
	BestEnemy tie;
	tie.Offer(7, 1, 50, false);
	tie.Offer(6, 1, 50, false);
	KT1_CHECK_EQ(tie.id, 7);   // guard: the first offered keeps a tie
	tie.Offer(6, 1, 50, true);
	KT1_CHECK_EQ(tie.id, 6);   // patrol: the lower id
	// patrol: the nearer mex (lane 3) loses to the farther engineer (lane 1), as the original's FindBestEnemy
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_TANK, 0, 100, 100);
	rig.Put(4, DEF_TANK, 1, 200, 100);
	rig.Put(5, DEF_TANK, 1, 220, 100);
	rig.world.lanes[4] = 3;
	rig.world.lanes[5] = 1;
	rig.world.queues[1] = {Order(CommandKind::Patrol, 7, 0)};
	Actor a = rig.At(0);
	CheckPatrol(a, 1);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK_EQ(rig.world.log[0], std::string("insert 1 attack 5"));
	// control: equal lanes keep the nearest
	Rig same(testCase.StepsPerSecond());
	same.Put(1, DEF_TANK, 0, 100, 100);
	same.Put(4, DEF_TANK, 1, 200, 100);
	same.Put(5, DEF_TANK, 1, 220, 100);
	same.world.queues[1] = {Order(CommandKind::Patrol, 7, 0)};
	Actor s = same.At(0);
	CheckPatrol(s, 1);
	KT1_CHECK_EQ(same.world.log[0], std::string("insert 1 attack 4"));
}
