/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The fake world of the busy-unit turn's cases (Core/Orders/TurnRun.h): it logs every order given.

#ifndef KT1_TEST_ORDERS_TURN_RUN_FAKE_H
#define KT1_TEST_ORDERS_TURN_RUN_FAKE_H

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
			if ((v.x - x) * (v.x - x) + (v.z - z) * (v.z - z) <= r * r && falseOf.count(id) == 0)
				out.push_back(id);
		}
	}
	std::map<UnitId, UnitId> falseOf;   // IN2: a false contact and its jammer; InCylinder leaves it out
	void GuardTargets(UnitId, const UnitView& me, float reach, float jammerReach, std::vector<UnitId>& out) override {
		const auto off = [&](UnitId u) { return std::hypot(units[u].x - me.x, units[u].z - me.z); };
		InCylinder(me.x, me.z, reach, out);
		for (const auto& [contact, jammer]: falseOf)
			if (off(contact) <= reach && off(jammer) <= jammerReach) out.push_back(contact);
	}
	bool Seen(int32_t, UnitId u) override { return u != radarOnly; }
	bool Blip(int32_t, UnitId) override { return true; }
	std::map<UnitId, int32_t> lanes;   // DS-000051: an enemy's target-priority lane; unset: 0
	int32_t TargetLane(UnitId, UnitId e) override { const auto it = lanes.find(e); return it == lanes.end() ? 0 : it->second; }
	UnitId Building(UnitId u) override { return building.count(u) ? building[u] : NO_UNIT; }
	std::map<UnitId, std::pair<int32_t, bool>> atWork;   // what a builder reclaims now, and whether that is a feature
	bool Reclaiming(UnitId u, int32_t target, bool feature) override {
		const auto it = atWork.find(u);
		return it != atWork.end() && it->second == std::pair(target, feature);
	}
	WayIn way = WayIn::Open;
	int32_t laterLooks = 0;   // so many questions are put off first
	WayIn WayTo(UnitId, float, float, float) override { return laterLooks-- > 0 ? WayIn::Later : way; }
	std::map<UnitId, UnitId> capturing;
	bool Capturing(UnitId u, UnitId target) override { const auto it = capturing.find(u); return it != capturing.end() && it->second == target; }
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
	std::vector<GuardSpot> blocked;   // no unit can stand there
	bool CanStand(int32_t, float x, float, float z) override {
		return std::none_of(blocked.begin(), blocked.end(), [&](const GuardSpot& b) { return b.x == x && b.z == z; });
	}
	bool ShieldHasRoom(UnitId) override { return shield; }
	bool SiteOrUpgrade(UnitId u) override { return u == upgrading; }
	UnitId upgrading = NO_UNIT;
	UnitId enhancing = NO_UNIT;
	bool WorksOnItself(UnitId u) override { return u != NO_UNIT && (u == upgrading || u == enhancing); }
	bool BuildsStructure(UnitId, int32_t buildId) override { return buildId != notBuildable; }
	int32_t notBuildable = 0;        // a build order's id no unit here can place
	std::map<UnitId, RingView> rings;
	bool Ring(UnitId u, RingView& out) override {
		const auto it = rings.find(u);
		if (it == rings.end()) return false;
		out = it->second;
		return true;
	}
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
		Mend(u);
	}
	void ReaimBegins(UnitId u) override { reaims.push_back(u); aiming = true; }
	void ReaimEnds() override { aiming = false; }
	std::vector<UnitId> reaims;      // the guards whose own walk was aimed anew
	bool aiming = false;
	// BuilderCAI::ExecuteGuard: with the guard in front, a repair of its damaged unit goes ahead of it
	bool engineMends = false;
	void Mend(UnitId u) {
		auto& q = queues[u];
		if (!engineMends || q.empty() || q[0].kind != CommandKind::Guard)
			return;
		const UnitView& g = units[static_cast<UnitId>(q[0].params[0])];
		if (!(g.health < g.maxHealth))
			return;
		OrderView v;
		v.kind = CommandKind::Repair;
		v.internal = true;
		v.tag = nextTag++;
		v.numParams = 1;
		v.params[0] = q[0].params[0];
		q.insert(q.begin(), v);
	}
	bool Insert(UnitId u, const StepOrderSpec& s, uint32_t& tag) override {
		log.push_back("insert " + std::to_string(u) + " " + CommandKindName(s.kind) + " "
		              + std::to_string(static_cast<int>(s.params[0])));
		if (refuse)
			return false;
		OrderView v;
		v.kind = s.kind;
		v.id = s.id;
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
		builder.Set(DefFlag::PatrolHelper, true);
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

#endif
