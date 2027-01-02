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
#include "Game/KT1/Core/Pickup/FerryRider.h"

namespace KT1::Core::Pickup {

constexpr uint32_t SAVE_VERSION = 8;   // DESIGN: the save's format (3: the factory ferry, Q-PORT11D-A; 4: Member.waits; 5: Kind.board; 6: ferryRiders; 7: Member.right, front; 8: Member.batch)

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
// A rider that came to the pickup point is lifted only once the transport is there, however near it passes on its way in (PARITY:faf-re
// unit/tasks/CUnitCallTransport.cpp:234-236, ai/CAiTransportImpl.cpp:1619-1630). Lifted on the way it held the transport up, and the others
// waited (MO10, L22374). DESIGN: one that stays where it is, because it cannot come, is fetched as the transport reaches it
constexpr bool MayHandOver(bool cameToPoint, bool transportThere) { return !cameToPoint || transportThere; }
// The transport's own load gate asks the same as the hand-over: a rider that was handed over is lifted from where it waits,
// however far inside `board` that is. Asked by the reach alone, a load whose front rider waited further out never started.
constexpr bool MayLift(float distance, float reach, bool handedOver) { return handedOver || reach <= 0 || distance <= reach; }
// R5: a unit under a job that gets another task leaves the load. One already aboard has left nothing: the Stop that AttachUnit
// gives a working builder comes before UnitLoaded ends its job, and dropping it there removed the transport's own load order
// while the engine was still carrying it out (L21777: CCommandAI::FinishCommand on an empty queue)
constexpr bool LeavesLoad(bool aboard, bool internal, bool keeps, bool shift, bool stopOrRemove) {
	return !aboard && !internal && !keeps && (!shift || stopOrRemove);
}

struct Member {
	int32_t unit = 0, way = NONE, bestAt = 0;
	bool creep = false, moving = false;   // moving: our move order to (mx, mz)
	float best = 0, mx = 0, mz = 0;
	bool waits = false;                   // DS-000091: a Shift load: it runs its own earlier orders first
	float right = 0, front = 0;           // MO10: its attach point, from the transport's middle
	int32_t batch = 0;                    // MO10: its queued load command's number in the job (Job::ReadyLoad); 0: it came by no queued command
	template<class A> void Walk(A& a) { a(unit, way, bestAt, creep, moving, best, mx, mz, waits, right, front, batch); }
	// a queued load leaves the unit's orders alone; the walk we gave it ourselves is not one of them
	static bool KeepsOrders(bool queued, bool hasOrders, bool ourWalk) { return queued && hasOrders && !ourWalk; }
	bool Queued() const { return waits && batch > 0; }
	// its own orders have run: true once, when it may start for the transport
	bool OrdersDone(bool queueEmpty) {
		if (!waits || batch > 0 || !queueEmpty) return false;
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
	int32_t NextBatch() const {
		int32_t last = 0;
		for (const Member& m : seq) last = std::max(last, m.batch);
		return last + 1;
	}
	// the number for one more rider of the command being given, whose earlier riders are `joined`. Some of them may be of a part of it
	// that was not queued
	int32_t BatchOf(const std::vector<int32_t>& joined) const {
		for (const Member& m : seq) if (m.Queued() && std::find(joined.begin(), joined.end(), m.unit) != joined.end()) return m.batch;
		return NextBatch();
	}
	// MO10 (PARITY:faf-re unit/tasks/CUnitLoadUnits.cpp:535-558): a queued load command waits, and its transport with it, until each of its
	// riders has come to it in its own queue (`ready`); only then is it settled who fits. `cargo`: the rider of the transport's front
	// pickup. That command's riders, in the order given; empty: one is still busy, or `cargo` came by no queued command
	template<class F> std::vector<int32_t> ReadyLoad(int32_t cargo, F ready) const {
		std::vector<int32_t> out;
		const auto front = std::find_if(seq.begin(), seq.end(), [cargo](const Member& m) { return m.unit == cargo && m.Queued(); });
		if (front == seq.end()) return out;
		for (const Member& m : seq) {
			if (!m.Queued() || m.batch != front->batch) continue;
			if (!ready(m.unit)) return {};
			out.push_back(m.unit);
		}
		return out;
	}
	// the riders that have their places: all but those that still wait for their command's turn
	std::vector<int32_t> Placed() const {
		std::vector<int32_t> out;
		for (const Member& m : seq) if (!m.Queued()) out.push_back(m.unit);
		return out;
	}
	// UI-GAP-024 R7: a rider walking straight to a waiting ferry comes after all earlier reservations.
	std::vector<int32_t> PendingBefore(int32_t cargo) const {
		std::vector<int32_t> pending;
		for (const Member& m : seq) if (m.unit != cargo && !m.Queued()) pending.push_back(m.unit);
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
	FerryRiders ferryRiders;              // by unit: it waits by its factory for the ferry, or rides it
	// 13-029: a gift or loss breaks the old factory's claim on the unit, in any of the three roles.
	void LeaveFactoryFerry(int32_t unit) {
		std::erase_if(factoryFerry, [unit](const auto& entry) {
			return entry.first == unit || entry.second.factory == unit;
		});
		factoryRiders.erase(unit);
		ferryRiders.erase(unit);
		for (auto& [factory, riders] : factoryRiders) std::erase(riders, unit);
	}
	// An upgrade replaces the unit, and the old one's death drops its ferry, those who wait for it and every kept order that names it
	// (code review, 2 January 2027). Taken before that death and given back under the new unit's id
	struct FerryCarry {
		std::vector<std::pair<int32_t, FactoryFerry>> transports;
		std::vector<int32_t> waiting;
		std::vector<std::pair<int32_t, FerryRider>> riders;
	};
	FerryCarry CarryFerry(int32_t old) const {
		FerryCarry carry;
		for (const auto& [transport, ferry] : factoryFerry) if (ferry.factory == old) carry.transports.emplace_back(transport, ferry);
		if (const auto it = factoryRiders.find(old); it != factoryRiders.end()) carry.waiting = it->second;
		for (const auto& [unit, rider] : ferryRiders) if (NamesUnit(rider, old)) carry.riders.emplace_back(unit, rider);
		return carry;
	}
	void RestoreFerry(const FerryCarry& carry, int32_t old, int32_t made) {
		for (const auto& [transport, ferry] : carry.transports) factoryFerry[transport] = FactoryFerry{made, ferry.onTrip};
		if (!carry.waiting.empty()) factoryRiders[made] = carry.waiting;
		for (const auto& [unit, rider] : carry.riders) {
			FerryRider kept = rider;
			RenameUnit(kept, old, made);
			ferryRiders[unit] = std::move(kept);
		}
	}
	template<class A> void Walk(A& a) { a(values, kinds, jobs, jobOf, dropped, factoryFerry, factoryRiders, ferryRiders); }
};

// D1: the pickup point for a transport at (tx, tz) and the cargo's places; its second: the cargo's way.
// MO10 (PARITY:faf-re CUnitLoadUnits.cpp:451-458, 612-624): the riders' mean place; a transport that stands down with that point
// within `walk` of it stays where it is, and the riders come. `walk` 0: it flies, and always goes to the point
struct Plan {
	float x = 0, z = 0;
	int32_t way = WALK;
};
Plan PointFor(float tx, float tz, const std::vector<std::pair<float, float>>& cargo, float walk);

// MO10 (PARITY:faf-re CAiTransportImpl.cpp:700-716, 833-849; CUnitCallTransport.cpp:221-263): the place of an attach point.
// The rider's attach point (right, front); one further out than it could board from (a model or data set of another size): the middle.
void SetAttach(Member& m, float right, float front, const Kind& kind);
struct Facing { float x = 0, z = 1; };
// the way from the transport to the pickup point, whatever way it faces; `own` when it is right there
Facing PickupFacing(float tx, float tz, float px, float pz, Facing own);
// A transport on its way: the rider waits at the pickup point plus twice the offset, turned to the pickup facing; none with a single
// attach point (the original turns that one to the rider, which moves no place)
std::pair<float, float> WaitPlace(float px, float pz, Facing pickup, const Member& m, bool onePoint);
// One that is ready, at (tx, tz) facing `own`: a walker goes to the attach point itself and is lifted there; any other: to the middle
std::pair<float, float> LiftPlace(float tx, float tz, Facing own, const Member& m);
// The rider's distance to it. One that was handed over counts from the attach point's circle: the engine turns the transport to each rider
// it lifts, and one that waits at twice the offset would be out of `board` again half a turn on, with nobody to call it nearer
float BoardDistance(float cx, float cz, float tx, float tz, Facing own, const Member& m);

// The riders of one command set themselves to the slots in the order of their mass figure, equal ones the nearest first
// (IAiCommandDispatchImpl.cpp:522-550, CUnitLoadUnits.cpp:74-125, 377-399, 404-435), also when two commands come in the same step of the
// game; those that have a place already keep it, before them (CAiTransportImpl.cpp:1394-1404).
struct Batch {
	int32_t frame = -1;
	uint32_t command = 0;   // OneCommand::Now(): 0 is an order to one unit, always a batch of its own
	std::map<int32_t, std::vector<int32_t>> riders;   // by transport
	std::vector<int32_t>& Of(int32_t transport, int32_t nowFrame, uint32_t nowCommand) {
		if (nowCommand == 0 || nowCommand != command || nowFrame != frame) riders.clear();
		frame = nowFrame;
		command = nowCommand;
		return riders[transport];
	}
};
// A load order that is not queued ends the load before it (PARITY:faf-re sim/Sim.cpp:3409-3412 the command clears the transport's queue;
// unit/tasks/CUnitLoadUnits.cpp:293-325, ai/CAiTransportImpl.cpp:724-730 the riders not yet aboard lose their places and stop;
// unit/tasks/CUnitCallTransport.cpp:217-219 their own orders end). Its first rider does that, the others of the command join it.
// `route`: a transport on a ferry route calls its riders itself, a few at a time, and they join
constexpr bool EndsEarlierLoad(bool queued, bool route, bool firstRider) { return !queued && !route && firstRider; }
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
