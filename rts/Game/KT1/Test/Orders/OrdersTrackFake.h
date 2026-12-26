/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Test helpers of the move tracking: a State with a few defs, the run's params and a small world that answers a walk
// (TrackPort). Used by the OrdersTrack*Test.cpp files.

#ifndef KT1_TEST_ORDERS_TRACK_FAKE_H
#define KT1_TEST_ORDERS_TRACK_FAKE_H

#include <cmath>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Orders/OrdersConfig.h"
#include "Game/KT1/Core/Orders/TrackTrace.h"

namespace KT1::Test::Track {

using namespace KT1::Core::Orders;
using KT1::Core::Rate;

constexpr int32_t UNITS = 64;
constexpr int32_t DEFS = 6;
constexpr float MAP = 4096;
constexpr int32_t LAND = 1;
constexpr int32_t SHIP = 2;
constexpr int32_t WALL = 3;        // an immobile unit, half sides 16
constexpr int32_t PLANT = 4;       // a factory, half sides 48 by 32
constexpr int32_t FOLLOWER = 5;    // a land unit on the fork's move type
constexpr int32_t PLANE = 6;
constexpr float SQUARES = 65536;   // a whole flood

inline Trig StdTrig() {
	Trig t;
	t.cos = [](float a) { return std::cos(a); };
	t.sin = [](float a) { return std::sin(a); };
	t.atan2 = [](float y, float x) { return std::atan2(y, x); };
	return t;
}

inline void SetDefs(State& s) {
	for (const int32_t d: {LAND, SHIP, FOLLOWER, PLANE}) {
		s.defs[d].Set(DefFlag::CanMove, true);
		s.defs[d].halfX = 8;
		s.defs[d].halfZ = 8;
	}
	s.defs[PLANE].Set(DefFlag::CanFly, true);
	s.defs[SHIP].Set(DefFlag::Naval, true);
	s.defs[FOLLOWER].Set(DefFlag::OwnMove, true);
	s.defs[WALL].halfX = 16;
	s.defs[WALL].halfZ = 16;
	s.defs[PLANT].Set(DefFlag::Factory, true);
	s.defs[PLANT].halfX = 48;
	s.defs[PLANT].halfZ = 32;
}

inline std::unique_ptr<State> NewState() {
	auto s = std::make_unique<State>();
	s->Init(UNITS, DEFS, MAP, MAP, OrdersConfig{});
	SetDefs(*s);
	return s;
}

inline TrackRun NewRun(int stepsPerSecond) {
	Rate::SetStepsPerSecond(stepsPerSecond);
	TrackRun run;
	run.params = MakeTrackParams(OrdersConfig{});
	run.params.trig = StdTrig();
	run.settings.mapX = MAP;
	run.settings.mapZ = MAP;
	run.ids = {1, 2, 10, 128};
	return run;
}

inline FillAnswer Fill(Reach verdict, float nx = 0, float nz = 0, float visited = 100, bool nearest = true) {
	FillAnswer a;
	a.verdict = verdict;
	a.hasNearest = nearest;
	a.nx = nx;
	a.nz = nz;
	a.hasVisited = true;
	a.visited = visited;
	return a;
}

struct Entry {
	CommandKind kind = CommandKind::Move;
	uint32_t tag = 0;
	float x = 0, z = 0;
	bool internal = false;
};

struct Unit {
	TrackFacts facts;
	std::vector<Entry> queue;      // front first
	std::vector<AheadUnit> ahead;
	FillAnswer fill = Fill(Reach::Reachable);
	bool inFactory = false;
	bool boxed = false;
	bool inside = false;
	uint8_t shape = 0;
	int room = 0;                  // the closed area it stands in; 0: its area is never shared
	RouteFacts route;
};

struct World final : TrackPort {
	std::map<UnitId, Unit> units;
	uint32_t nextTag = 100;
	bool dropInserts = false;      // an inserted order is gone at once
	std::vector<std::string> fills;   // "unit:kind" of every fill, ties apart
	int probes = 0;
	std::set<int> rooms;           // filled in this pass (the caller empties it)

	Unit& Add(UnitId id, int32_t def, float x, float z) {
		Unit& u = units[id];
		u.facts.unit = id;
		u.facts.defId = def;
		u.facts.x = x;
		u.facts.z = z;
		return u;
	}
	uint32_t Order(UnitId id, float gx, float gz) {
		units[id].queue = {{CommandKind::Move, ++nextTag, gx, gz, false}};
		return nextTag;
	}

	bool Read(UnitId unit, TrackFacts& facts) override {
		const auto it = units.find(unit);
		if (it == units.end())
			return false;
		facts = it->second.facts;
		facts.hasCommand = !it->second.queue.empty();
		if (facts.hasCommand) {
			const Entry& e = it->second.queue.front();
			facts.kind = e.kind;
			facts.tag = e.tag;
			facts.goalX = e.x;
			facts.goalZ = e.z;
			facts.internal = e.internal;
			facts.nextTag = (it->second.queue.size() > 1) ? it->second.queue[1].tag : 0;
		}
		return true;
	}
	bool InFactory(const TrackFacts& f) override { return units[f.unit].inFactory; }
	bool BoxedIn(const TrackFacts& f) override { return units[f.unit].boxed; }
	bool InsideStructure(const TrackFacts& f) override { return units[f.unit].inside; }
	std::span<const AheadUnit> Ahead(UnitId unit, float, float, float) override { return units[unit].ahead; }
	FillAnswer Fill(UnitId unit, float, float, FillKind kind) override {
		const char* name = (kind == FillKind::Order) ? "order" : (kind == FillKind::Refill) ? "refill" : "drop";
		fills.push_back(std::to_string(unit) + ":" + name);
		if (units[unit].room != 0)
			rooms.insert(units[unit].room);
		return units[unit].fill;
	}
	bool FillKnown(UnitId unit, float, float, FillAnswer& answer) override {
		if (!rooms.contains(units[unit].room))
			return false;
		fills.push_back(std::to_string(unit) + ":known");
		answer = units[unit].fill;
		answer.cost = 1 + static_cast<int32_t>(answer.visited) / 64;
		return true;
	}
	// every tie point on the near side of the goal is reachable
	FillAnswer Probe(UnitId unit, int32_t, float& x, float& z) override {
		++probes;
		FillAnswer a = units[unit].fill;
		a.verdict = Reach::Reachable;
		a.nx = x;
		a.nz = z;
		return a;
	}
	uint8_t Shape(UnitId unit) override { return units[unit].shape; }
	RouteFacts Route(UnitId unit) override { return units[unit].route; }
	float GroundHeight(UnitId, float x, float z) override { return (x + z) / 100; }
	void SetStopPoint(UnitId, float, float) override {}
	void Give(const TrackOrder& order) override {
		std::vector<Entry>& q = units[order.unit].queue;
		if (order.kind == TrackOrderKind::InsertMove) {
			if (!dropInserts)
				q.insert(q.begin(), {CommandKind::Move, ++nextTag, order.x, order.z, false});
			return;
		}
		std::erase_if(q, [&](const Entry& e) { return e.tag == order.tag; });
	}
	bool FrontTag(UnitId unit, uint32_t& tag) override {
		const std::vector<Entry>& q = units[unit].queue;
		if (q.empty())
			return false;
		tag = q.front().tag;
		return true;
	}
	void Failed(UnitId, FailReason) override {}
};

inline const MoveTrack* TrackOf(const State& s, UnitId unit) {
	const auto slot = s.SlotOf(unit);
	return (slot != KT1::Core::DenseIndex::NONE && s.move[slot].active) ? &s.move[slot] : nullptr;
}

} // namespace KT1::Test::Track

#endif
