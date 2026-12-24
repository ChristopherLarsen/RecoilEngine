/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: transport pickup (ord_pickup.lua, REQ ORD-013): what the rule keeps and the pickup point. No engine include.

#ifndef KT1_CORE_PICKUP_STATE_H
#define KT1_CORE_PICKUP_STATE_H

#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Pickup/FactoryFerry.h"

namespace KT1::Core::Pickup {

constexpr uint32_t SAVE_VERSION = 5;   // DESIGN: the save's format (3: the factory ferry, Q-PORT11D-A; 4: Member.waits; 5: Kind.board)

// The two boarding phases keep the original travel plan in the saved way field.
enum Way : int32_t { NONE = 0, WALK = 1, STAY = 2, BOARD_WALK = 3, BOARD_STAY = 4 };   // DESIGN: pickup phases

struct Kind {   // a transport def's, elmos
	float reach = 0, walk = 0;
	// MO10 (PARITY:faf-re CUnitCallTransport.cpp:234-255): riders this near rise together once the transport is at the pickup
	// point; twice the transport's longer footprint side
	float board = 0;
	template<class A> void Walk(A& a) { a(reach, walk, board); }
	bool Boards(float distance, bool transportThere) const { return distance <= reach || (transportThere && distance <= board); }
};
// The transport's own load gate asks the same as the hand-over: a rider that was handed over is lifted from where it waits,
// however far inside `board` that is. Asked by the reach alone, a load whose front rider waited further out never started.
constexpr bool MayLift(float distance, float reach, bool handedOver) { return handedOver || reach <= 0 || distance <= reach; }
struct Member {
	int32_t unit = 0, way = NONE, bestAt = 0;
	bool creep = false, moving = false;   // moving: our move order to (mx, mz)
	float best = 0, mx = 0, mz = 0;
	bool waits = false;                   // DS-000091: a Shift load: it runs its own earlier orders first
	template<class A> void Walk(A& a) { a(unit, way, bestAt, creep, moving, best, mx, mz, waits); }
	// a queued load leaves the unit's orders alone; the walk we gave it ourselves is not one of them
	static bool KeepsOrders(bool queued, bool hasOrders, bool ourWalk) { return queued && hasOrders && !ourWalk; }
	// its own orders have run: true once, when it may start for the transport
	bool OrdersDone(bool queueEmpty) {
		if (!waits || !queueEmpty) return false;
		waits = false;
		return true;
	}
	bool Boarding() const { return way == BOARD_WALK || way == BOARD_STAY; }
	int32_t Travel() const { return way == BOARD_WALK ? WALK : way == BOARD_STAY ? STAY : way; }
	void HandedOver() { way = Travel() == WALK ? BOARD_WALK : BOARD_STAY; }
	void CancelRetry() { way = Travel(); }
	// 13-075: one more attempt if the engine dropped our first load.
	bool Retry(bool sameJob, bool eligible, float distance, float reach) {
		const bool handed = Boarding();
		CancelRetry();
		return handed && sameJob && eligible && distance <= reach;
	}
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
	// UI-GAP-024 R7: a rider walking straight to a waiting ferry comes after all earlier reservations.
	std::vector<int32_t> PendingBefore(int32_t cargo) const {
		std::vector<int32_t> pending;
		for (const Member& m : seq) if (m.unit != cargo) pending.push_back(m.unit);
		return pending;
	}
};
// One order of a transport's queue as the load rule sees it.
struct CargoOrder { int32_t cargo = 0; bool loads = false, unloads = false; };
// After DS-000178 a queued order is always appended, so the rule itself keeps one pickup per unit and trip: true when the
// queue still loads `cargo` after its last unload (a load behind an unload is the next trip and stands on its own).
inline bool LoadStands(const std::vector<CargoOrder>& queue, int32_t cargo) {
	for (auto o = queue.rbegin(); o != queue.rend() && !o->unloads; ++o) if (o->loads && o->cargo == cargo) return true;
	return false;
}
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
	// 13-029: a gift or loss breaks the old factory's claim on the unit, in any of the three roles.
	void LeaveFactoryFerry(int32_t unit) {
		std::erase_if(factoryFerry, [unit](const auto& entry) {
			return entry.first == unit || entry.second.factory == unit;
		});
		factoryRiders.erase(unit);
		for (auto& [factory, riders] : factoryRiders) std::erase(riders, unit);
	}
	template<class A> void Walk(A& a) { a(values, kinds, jobs, jobOf, dropped, factoryFerry, factoryRiders); }
};

// D1: the pickup point for a transport at (tx, tz) and the cargo's places; its second: the cargo's way.
// MO10 (PARITY:faf-re CUnitLoadUnits.cpp:451-458, 612-624): the riders' mean place; a transport that stands down with that point
// within `walk` of it stays where it is, and the riders come. `walk` 0: it flies, and always goes to the point
struct Plan {
	float x = 0, z = 0;
	int32_t way = WALK;
};
Plan PointFor(float tx, float tz, const std::vector<std::pair<float, float>>& cargo, float walk);

// MO10 (PARITY:faf-re CAiTransportImpl.cpp:701-716, 833-849; CUnitCallTransport.cpp:221-263): each walker waits at the pickup point
// plus twice its attach point's offset (right, front) from the transport, turned to the pickup facing (fx, fz); from there it is
// lifted, `board` counted from its own attach point. A point further out than it could board from (a model or data set of another
// size) gives the pickup point itself.
std::pair<float, float> WaitPlace(float px, float pz, float fx, float fz, float right, float front, const Kind& kind);
// where a rider is lifted, the transport at (tx, tz): a walker's attach point, half way out to its place; any other's: the transport
std::pair<float, float> LiftPlace(float tx, float tz, const Job& job, const Member& m);
// the rider's distance to it
float BoardDistance(float cx, float cz, float tx, float tz, const Job& job, const Member& m);

// The riders of one order set themselves to the slots in the order of their mass figure, equal ones the nearest first
// (CUnitLoadUnits.cpp:74-125, 399, 404-435); those of earlier orders keep theirs, before them.
struct Weight { float mass = 0, dist2 = 0; };
template<class F> void HeavyFirst(std::vector<Member>& seq, const std::vector<int32_t>& joined, F weightOf) {
	const auto isNew = [&joined](const Member& m) { return std::find(joined.begin(), joined.end(), m.unit) != joined.end(); };
	const auto from = std::stable_partition(seq.begin(), seq.end(), [&](const Member& m) { return !isNew(m); });
	std::stable_sort(from, seq.end(), [&](const Member& a, const Member& b) {
		const Weight x = weightOf(a.unit), y = weightOf(b.unit);
		return x.mass != y.mass ? x.mass > y.mass : x.dist2 < y.dist2;
	});
}

} // namespace KT1::Core::Pickup

#endif
