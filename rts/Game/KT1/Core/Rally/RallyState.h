/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: factory rally, exit and assist (ord_rally.lua, fac_guard.lua): what the rule keeps. No engine include.

#ifndef KT1_CORE_RALLY_STATE_H
#define KT1_CORE_RALLY_STATE_H

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Rally/DrivenExit.h"

namespace KT1::Core::Rally {

constexpr uint32_t SAVE_VERSION = 3;   // DESIGN: the save's format (2: the driven exits, FAC-002 v8; 3: a rally set by script, FAC-002 v9 R8e)

struct KeptOrder {
	int32_t cmd = 0, target = -1;
	bool point = true;
	float x = 0, y = 0, z = 0;
	template<class A> void Walk(A& a) { a(cmd, target, point, x, y, z); }
};
// PARITY:faf-re CFactoryBuildTask.cpp:337-365, :460-498: the moves a unit loaded by its factory's ferry does not get: those at the head of the rally
inline std::size_t LeadingMoves(const std::vector<KeptOrder>& rally, int32_t moveCmd) {
	std::size_t n = 0;
	while (n < rally.size() && rally[n].cmd == moveCmd && rally[n].point) ++n;
	return n;
}
struct Point {   // map units
	float side = 0, fwd = 0;
	template<class A> void Walk(A& a) { a(side, fwd); }
};
struct Held {    // ECO-012 v4 R3 (b): at rest until
	int32_t at = 0;
	float speed = 0;
	template<class A> void Walk(A& a) { a(at, speed); }
};
struct Leaving {   // an aircraft or ship with a rally, watched for the engine's own step
	int32_t fac = 0, at = 0, till = 0, given = 0;
	float fx = 0, fz = 0;
	bool hasSide = false, sideGiven = false;
	float x = 0, y = 0, z = 0;   // the side point
	std::optional<int32_t> sideTag;
	template<class A> void Walk(A& a) { a(fac, at, till, given, fx, fz, hasSide, sideGiven, x, y, z, sideTag); }
};
struct Assist {   // FactoryGuard.h AssistRecord
	int32_t of = -1, at = 0, n0 = 0, def = 0, waitAt = 0;
	bool waiting = false;
	template<class A> void Walk(A& a) { a(of, at, n0, def, waitAt, waiting); }
};
struct Values {
	float moveOffDelay = 0, exitSide = 0, exitFwd = 0, assistStart = 0;   // seconds, map units, map units, seconds
	template<class A> void Walk(A& a) { a(moveOffDelay, exitSide, exitFwd, assistStart); }
};
struct State {
	Values values;
	std::map<int32_t, std::vector<Point>> points, pointsSet;   // by factory def; pointsSet: a test's
	std::map<int32_t, std::vector<KeptOrder>> rally;           // by factory
	std::map<int32_t, Held> held;
	std::map<int32_t, Leaving> leaving;
	std::map<int32_t, Assist> assist;                          // by assisting factory
	// 03-031, 10-001: use the last factory's rally even in a long chain.
	// An existing loop or a new link back to the helper has no valid root.
	int32_t AssistRoot(int32_t helper, int32_t lead) const {
		for (std::size_t left = assist.size(); lead != helper && lead >= 0; --left) {
			const auto it = assist.find(lead);
			if (it == assist.end()) return lead;
			if (left == 0) break;
			lead = it->second.of;
		}
		return -1;
	}
	bool CanAssist(int32_t helper, int32_t lead) const {
		return AssistRoot(helper, lead) >= 0;
	}
	// OR2c, PARITY:faf-re CUnitGuardTask.cpp:742-782: a helper is served by the first factory up its chain that has a unit
	// to spare; spare(factory) says so. -1: none has, or the chain is a loop
	template<class Spare> int32_t AssistSource(int32_t helper, int32_t lead, Spare spare) const {
		if (!CanAssist(helper, lead)) return -1;
		for (;;) {
			if (spare(lead)) return lead;
			const auto it = assist.find(lead);
			if (it == assist.end()) return -1;
			lead = it->second.of;
		}
	}
	// DS-000096 (parity: guards on a factory move to its upgrade): an upgrade replaces the factory's unit, and the old one's
	// death drops its assist records. Taken before that death and given back under the new unit's id: those of the factories
	// that assist it, and its own when it assists another. The clock (`at`) runs on; a hand-off half asked starts again.
	struct AssistCarry {
		std::optional<Assist> own;
		std::vector<std::pair<int32_t, Assist>> helpers;
	};
	AssistCarry CarryAssist(int32_t old) const {
		AssistCarry carry;
		for (const auto& [helper, record] : assist) {
			if (helper == old) carry.own = record;
			else if (record.of == old) carry.helpers.emplace_back(helper, record);
		}
		return carry;
	}
	void RestoreAssist(const AssistCarry& carry, int32_t made) {
		const auto put = [this](int32_t helper, Assist record, int32_t of) {
			record.of = of;
			record.waiting = false;
			assist[helper] = record;
		};
		if (carry.own) put(made, *carry.own, carry.own->of);
		for (const auto& [helper, record] : carry.helpers) put(helper, record, made);
	}
	std::map<int32_t, DrivePlan> driven;                       // by unit: driven out of its factory (FAC-002 v8 R8d)
	std::map<int32_t, bool> scriptRally;                       // by factory: its rally was set by script (FAC-002 v9 R8e)
	std::map<int32_t, int32_t> drivenRally;                    // by unit: driven to the rally of this factory (R8e)
	// A direct stop is consumed immediately, so the drive cannot wait
	// to see it at the front of the queue on the next frame.
	bool StopExit(int32_t unit) {
		leaving.erase(unit);
		drivenRally.erase(unit);
		return driven.erase(unit) != 0;
	}
	// Factory rallies kept outside the native queue have no command death dependency.
	// Forget references before an id can be reused, including a removed ferry beacon.
	template<class Publish> void TargetGone(int32_t unit, Publish publish) {
		for (auto it = rally.begin(); it != rally.end();) {
			const int32_t factory = it->first;
			auto& orders = it->second;
			const auto removed = std::erase_if(orders, [unit](const KeptOrder& order) {
				return !order.point && order.target == unit;
			});
			if (removed && orders.empty()) {
				scriptRally.erase(factory);
				it = rally.erase(it);
			} else ++it;
			if (removed) publish(factory);
		}
		std::erase_if(assist, [unit](const auto& pair) { return pair.second.of == unit; });
		std::erase_if(leaving, [unit](const auto& pair) { return pair.second.fac == unit; });
		std::erase_if(drivenRally, [unit](const auto& pair) { return pair.second == unit; });
	}
	template<class A> void Walk(A& a) { a(values, points, pointsSet, rally, held, leaving, assist, driven, scriptRally, drivenRally); }
	template<class A> void WalkV2(A& a) { a(values, points, pointsSet, rally, held, leaving, assist, driven); }
	template<class A> void WalkV1(A& a) { a(values, points, pointsSet, rally, held, leaving, assist); }
	const std::vector<Point>* PointsOf(int32_t def) const {
		const auto s = pointsSet.find(def);
		if (s != pointsSet.end()) return &s->second;
		const auto it = points.find(def);
		return it != points.end() ? &it->second : nullptr;
	}
};

} // namespace KT1::Core::Rally

#endif
