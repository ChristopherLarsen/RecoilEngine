/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: transport pickup (ord_pickup.lua, REQ ORD-013): what the rule keeps and the pickup point. No engine include.

#ifndef KT1_CORE_PICKUP_STATE_H
#define KT1_CORE_PICKUP_STATE_H

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Pickup/FactoryFerry.h"

namespace KT1::Core::Pickup {

constexpr uint32_t SAVE_VERSION = 3;   // DESIGN: the save's format (3: the factory ferry, Q-PORT11D-A)

enum Way : int32_t { NONE = 0, WALK = 1, STAY = 2 };   // DESIGN: what a cargo unit does: codes

struct Kind {   // a transport def's, elmos
	float reach = 0, walk = 0;
	template<class A> void Walk(A& a) { a(reach, walk); }
};
struct Member {
	int32_t unit = 0, way = NONE, bestAt = 0;
	bool creep = false, moving = false;   // moving: our move order to (mx, mz)
	float best = 0, mx = 0, mz = 0;
	template<class A> void Walk(A& a) { a(unit, way, bestAt, creep, moving, best, mx, mz); }
};
struct Job {
	float px = 0, pz = 0, gx = 0, gz = 0;
	bool hasGoal = false;                 // gx, gz: the transport's move goal
	std::vector<Member> seq;
	template<class A> void Walk(A& a) { a(px, pz, gx, gz, hasGoal, seq); }
	Member* Of(int32_t c) {
		for (Member& m : seq) if (m.unit == c) return &m;
		return nullptr;
	}
};
struct Values {
	float creepShare = 0, strandSteps = 0;
	int32_t second = 1, creepEvery = 1;   // steps
	template<class A> void Walk(A& a) { a(creepShare, strandSteps, second, creepEvery); }
};
struct State {
	Values values;
	std::map<int32_t, Kind> kinds;        // by transport def
	std::map<int32_t, Job> jobs;          // by transport
	std::map<int32_t, int32_t> jobOf;     // cargo -> transport
	std::map<int32_t, std::string> dropped;   // cargo -> why it last left a load
	std::map<int32_t, FactoryFerry> factoryFerry;               // Q-PORT11D-A: by transport
	std::map<int32_t, std::vector<int32_t>> factoryRiders;      // Q-PORT11D-A: factory -> the units it made, waiting for a ferry
	template<class A> void Walk(A& a) { a(values, kinds, jobs, jobOf, dropped, factoryFerry, factoryRiders); }
};

// D1: the pickup point for a transport at (tx, tz) and the cargo's places; its second: the cargo's way
struct Plan {
	float x = 0, z = 0;
	int32_t way = WALK;
};
Plan PointFor(float tx, float tz, const std::vector<std::pair<float, float>>& cargo, float walk);

} // namespace KT1::Core::Pickup

#endif
