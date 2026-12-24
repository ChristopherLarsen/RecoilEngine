/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Pickup and ferry core cases (port-partial-11d): the assisted move's pairing (11-101), a transport joining a ferry
// route (11-079) and the loose-cluster travel of Q-FIELD (FRM-001 R5).

#include <utility>
#include <vector>

#include "Game/KT1/Core/Formations/FormationHold.h"
#include "Game/KT1/Core/Orders/FerryJoin.h"
#include "Game/KT1/Core/Orders/OrdersConfig.h"
#include "Game/KT1/Core/Pickup/AssistMove.h"
#include "Game/KT1/Core/Pickup/FactoryFerry.h"
#include "Game/KT1/Core/Pickup/LoadOnto.h"
#include "Game/KT1/Core/Pickup/PickupState.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core;

KT1_CASE("PICKUP-RETRY", "13-075: a dropped boarding retries once in reach, unless cancelled, replaced or no longer eligible") {
	for (const auto way : {Pickup::WALK, Pickup::STAY}) {
		Pickup::Member m;
		m.way = way;
		KT1_CHECK(!m.Retry(true, true, 5, 10));
		m.HandedOver();
		KT1_CHECK(m.Travel() == way && m.Retry(true, true, 10, 10));
		KT1_CHECK(!m.Retry(true, true, 5, 10));
		m.HandedOver();
		m.CancelRetry();
		KT1_CHECK(!m.Retry(true, true, 5, 10));
		m.HandedOver();
		KT1_CHECK(!m.Retry(false, true, 5, 10));
		m.HandedOver();
		KT1_CHECK(!m.Retry(true, false, 5, 10));
		m.HandedOver();
		KT1_CHECK(!m.Retry(true, true, 11, 10));
	}
}

KT1_CASE("PICKUP-SHIFT-WAITS", "DS-000091: a Shift-loaded unit keeps its orders and sets out once they are done") {
	KT1_CHECK(Pickup::Member::KeepsOrders(true, true, false));
	KT1_CHECK(!Pickup::Member::KeepsOrders(false, true, false));   // a plain load replaces them
	KT1_CHECK(!Pickup::Member::KeepsOrders(true, false, false));   // idle: it comes at once
	KT1_CHECK(!Pickup::Member::KeepsOrders(true, true, true));     // only our own walk is in its queue
	Pickup::Member m;
	KT1_CHECK(!m.OrdersDone(true));
	m.waits = true;
	KT1_CHECK(!m.OrdersDone(false) && m.waits);
	KT1_CHECK(m.OrdersDone(true) && !m.waits);
	KT1_CHECK(!m.OrdersDone(true));                                // once
}

KT1_CASE("PICKUP-LOAD-ONTO-ANY", "DS-000121: a load order ends the ferry route of any own transport, with or without pickup values") {
	Pickup::LoadOntoFacts f{true, true, false, true};
	KT1_CHECK(Pickup::TouchesFerry(f) && Pickup::TakenAsPickup(f));
	f.pickupKind = false;
	KT1_CHECK(Pickup::TouchesFerry(f) && !Pickup::TakenAsPickup(f));   // the route ends; the engine's order boards it
	f.riderFlies = true;
	KT1_CHECK(!Pickup::TouchesFerry(f));
	f.riderFlies = false;
	f.sameTeam = false;
	KT1_CHECK(!Pickup::TouchesFerry(f));
	KT1_CHECK(!Pickup::TouchesFerry({}));
}

KT1_CASE("PICKUP-FERRY-QUEUE", "11-047 a shifted beacon waits behind player orders without expiring at four commands") {
	const auto status = [](const std::vector<int>& queue) {
		return Orders::FindFerryGuard(queue, [](int id) { return id == 7; }, [](int id) { return id == 0; });
	};
	KT1_CHECK(status({0, 7, 5}) == Orders::FerryGuard::Active);
	KT1_CHECK(status({5, 7}) == Orders::FerryGuard::Queued);
	KT1_CHECK(status({1, 2, 3, 4, 5, 7}) == Orders::FerryGuard::Queued);
	KT1_CHECK(status({0, 1, 5}) == Orders::FerryGuard::Missing);
}

KT1_CASE("ASSIST-PAIR", "11-101: each land unit goes to the first transport with room that fits it; the rest walk") {
	const auto all = [](int32_t, int32_t) { return true; };
	const auto p = Pickup::PairAssist({{20, 1}, {10, 2}}, {7, 5, 6, 5, 8}, all);
	KT1_CHECK(p.size() == 3);
	KT1_CHECK(p[0] == std::make_pair(10, 5) && p[1] == std::make_pair(10, 6) && p[2] == std::make_pair(20, 7));   // 8 walks
	const auto some = Pickup::PairAssist({{10, 4}}, {1, 2}, [](int32_t, int32_t c) { return c != 1; });
	KT1_CHECK(some.size() == 1 && some[0] == std::make_pair(10, 2));                                             // 1 does not fit
	KT1_CHECK(Pickup::PairAssist({}, {1}, all).empty());
	KT1_CHECK(Pickup::PairAssist({{10, 2}}, {}, all).empty());
}

KT1_CASE("FERRY-JOIN-KIND", "11-079: an air transport's guard of a beacon or a ferrying transport joins that ferry") {
	Orders::FerryJoinFacts f;
	f.airTransport = true;
	f.sameTeam = true;
	f.targetMarker = true;
	KT1_CHECK(Orders::FerryJoinOf(f) == Orders::FerryJoin::Marker);
	f.targetMarker = false;
	f.targetFerrying = true;
	KT1_CHECK(Orders::FerryJoinOf(f) == Orders::FerryJoin::Transport);
	f.targetFerrying = false;
	KT1_CHECK(Orders::FerryJoinOf(f) == Orders::FerryJoin::None);                // a plain guard
	f.targetMarker = true;
	f.sameTeam = false;
	KT1_CHECK(Orders::FerryJoinOf(f) == Orders::FerryJoin::None);                // another team's beacon
	f.sameTeam = true;
	f.airTransport = false;
	KT1_CHECK(Orders::FerryJoinOf(f) == Orders::FerryJoin::None);                // a land unit's guard stays UI-GAP-024's
	f.airTransport = true;
	f.self = true;
	KT1_CHECK(Orders::FerryJoinOf(f) == Orders::FerryJoin::None);
}

KT1_CASE("FERRY-JOIN-ROUTE", "11-079: the joiner copies beacon, end and riders, starts its own trip; the beacon stays while shared") {
	Orders::FerryRoute src;
	src.active = true;
	src.marker = 42;
	src.ex = 100;
	src.ez = 200;
	src.riders = {3, 9};
	src.waiting = {9};
	src.onTrip = true;
	src.loaded = 2;
	Orders::FerryRoute dst;
	dst.trip = {1};
	Orders::JoinRoute(dst, src);
	KT1_CHECK(dst.active && dst.marker == 42 && dst.ex == 100 && dst.ez == 200 && dst.riders == src.riders);
	KT1_CHECK(dst.waiting.empty() && dst.trip.empty() && !dst.onTrip && dst.loaded == 0);
	Orders::State s;
	s.Init(64, 1, 1024.0f, 1024.0f, Orders::OrdersConfig{});
	for (const int t : {11, 12, 13}) {
		s.Track(t, 1);
		s.ferryUnits.Insert(t);
	}
	s.ferry[s.SlotOf(11)] = src;
	s.ferry[s.SlotOf(12)] = dst;
	s.ferry[s.SlotOf(13)] = dst;
	s.ferry[s.SlotOf(13)].marker = 7;
	Orders::SetFerryDestination(s, 42, 400, 0, 600);
	const auto& edited = s.ferry[s.SlotOf(11)];
	KT1_CHECK(edited.ex == 400 && edited.ez == 600 && edited.riders == src.riders && edited.waiting == src.waiting);
	KT1_CHECK(edited.onTrip && edited.loaded == 2 && !s.ferry[s.SlotOf(12)].onTrip);
	KT1_CHECK(s.ferry[s.SlotOf(12)].ex == 400 && s.ferry[s.SlotOf(13)].ex == 100);
	KT1_CHECK(Orders::FirstFerry(s, 42) == 11);
	s.ferryUnits.Erase(11);
	KT1_CHECK(Orders::FirstFerry(s, 42) == 12);
	s.ferry[s.SlotOf(12)].active = false;
	KT1_CHECK(Orders::FirstFerry(s, 42) == Orders::NO_UNIT);
}

KT1_CASE("FERRY-HELPER-ENDS", "MO11: a helper's route ends with the first transport's, not the other way round (PARITY: faf-re CUnitCommand.cpp:1539-1541, CUnitFerryTask.cpp:963-969)") {
	Orders::State s;
	s.Init(64, 1, 1024.0f, 1024.0f, Orders::OrdersConfig{});
	Orders::FerryRoute first;
	first.active = true;
	first.marker = 42;
	for (const int t : {11, 12, 13, 14}) {
		s.Track(t, 1);
		s.ferryUnits.Insert(t);
	}
	s.ferry[s.SlotOf(12)] = first;
	Orders::JoinRoute(s.ferry[s.SlotOf(11)], first);
	Orders::JoinRoute(s.ferry[s.SlotOf(13)], first);
	s.ferry[s.SlotOf(14)] = first;
	s.ferry[s.SlotOf(14)].marker = 7;
	KT1_CHECK(Orders::HelpersEnded(s, 12) == (std::vector<Orders::UnitId>{11, 13}));
	KT1_CHECK(Orders::HelpersEnded(s, 11).empty());   // a helper that leaves ends nobody
	KT1_CHECK(Orders::HelpersEnded(s, 14).empty());   // another beacon's route
}

KT1_CASE("FERRY-EDIT-TRIP", "a further ferry order on the way out: the points left, the old end, then the new end (PARITY: faf-re CUnitFerryTask)") {
	const std::vector<float> moves = {10, 1, 20, 30, 2, 40}, drop = {50, 3, 60}, end = {70, 4, 80};
	const auto edit = Orders::EditFerryTrip(true, false, moves, drop, end);
	KT1_CHECK(edit.change);
	KT1_CHECK(edit.points == std::vector<float>({10, 1, 20, 30, 2, 40, 50, 3, 60}));   // neither a point nor the old end is skipped
	const auto last = Orders::EditFerryTrip(true, false, {}, drop, end);
	KT1_CHECK(last.change && last.points == drop);
	KT1_CHECK(!Orders::EditFerryTrip(true, true, {}, drop, end).change);        // on its drop leg: this load is still for the old end
	KT1_CHECK(!Orders::EditFerryTrip(false, false, moves, drop, end).change);   // boarding or flying back: its queue stays
	KT1_CHECK(!Orders::EditFerryTrip(true, false, moves, {}, end).change);      // no order left: the ferry pass gives the drop
	KT1_CHECK(!Orders::EditFerryTrip(true, false, moves, drop, drop).change);   // the same end again
}

KT1_CASE("FERRY-LEAVE", "13-030/032: released or transferred units leave every queue and a lost beacon retires its shared routes") {
	Orders::State s;
	s.Init(64, 1, 1024.0f, 1024.0f, Orders::OrdersConfig{});
	for (const int t : {11, 12, 13}) {
		const auto slot = s.Track(t, 1);
		s.ferryUnits.Insert(t);
		auto& r = s.ferry[slot];
		r.active = true;
		r.marker = t == 13 ? 7 : 42;
		r.riders = {3, 9};
		r.arrived = {{3, 20}, {9, 10}};
		r.waiting = {9, 3};
	}
	auto& route = s.ferry[s.SlotOf(11)];
	route.trip = {3, 6};
	Orders::ForgetFerryUnit(s, 3);
	KT1_CHECK(route.trip == std::vector<Orders::UnitId>{6});
	KT1_CHECK(route.arrived.size() == 1 && route.arrived.front().unit == 9);
	KT1_CHECK(s.ferry[s.SlotOf(12)].riders == std::vector<Orders::UnitId>{9});
	KT1_CHECK(s.ferry[s.SlotOf(12)].waiting == std::vector<Orders::UnitId>{9});
	Orders::ForgetFerryUnit(s, 42);
	KT1_CHECK(!route.active && !s.ferryUnits.Contains(11) && !s.ferryUnits.Contains(12));
	KT1_CHECK(Orders::FirstFerry(s, 7) == 13);
}

KT1_CASE("PICKUP-RISE-TOGETHER", "MO10: a transport at the pickup point takes every rider within twice its footprint; one on the ground stays down for riders within 25") {
	const Pickup::Kind t1{3.2f, 200, 64};
	KT1_CHECK(t1.Boards(60, true) && !t1.Boards(60, false) && !t1.Boards(70, true) && t1.Boards(3, false));
	KT1_CHECK(Pickup::MayLift(9.2f, t1.reach, true));    // L21314 DROP-HEAVY: the front rider 9.2 out, handed over, was refused for good
	KT1_CHECK(!Pickup::MayLift(9.2f, t1.reach, false) && Pickup::MayLift(3, t1.reach, false) && Pickup::MayLift(500, 0, false));
	const std::vector<std::pair<float, float>> two{{100, 0}, {200, 0}}, one{{100, 0}};
	Pickup::Plan p = Pickup::PointFor(0, 0, two, 200);
	KT1_CHECK(p.x == 0 && p.way == Pickup::WALK);        // down, the mean within reach: the riders come
	p = Pickup::PointFor(0, 0, two, 0);
	KT1_CHECK(p.x == 150 && p.way == Pickup::WALK);      // in the air: it goes to the mean
	p = Pickup::PointFor(0, 0, two, 100);
	KT1_CHECK(p.x == 150 && p.way == Pickup::WALK);
	p = Pickup::PointFor(0, 0, one, 0);
	KT1_CHECK(p.x == 100 && p.way == Pickup::STAY);      // a lone rider waits where it stands
}

KT1_CASE("FERRY-RIDER-ORDERS", "MO11: a rider's own orders outlast the ride and are due once it is down; one ordered elsewhere drops them") {
	Orders::State s;
	const auto aboard = [](int u, int) { return u != 5; };
	bool lifted = true;
	const auto carried = [&](int) { return lifted; };
	Orders::KeepRiderOrders(s, 3, 9, {{10, 32, {100, 0, 200}}});
	Orders::KeepRiderOrders(s, 5, 9, {{10, 0, {1, 0, 2}}});
	Orders::KeepRiderOrders(s, 6, 9, {});                    // nothing queued: nothing kept, it stays where it is set down
	KT1_CHECK_EQ(s.riderOrders.size(), 2u);
	KT1_CHECK(Orders::TakeRiderOrders(s, aboard, carried).empty());
	KT1_CHECK(s.riderOrders.size() == 1 && s.riderOrders[0].unit == 3);   // 5 was ordered elsewhere
	Orders::RiderSetDown(s, 3, 9, {{15, 32, {7, 0, 8}}});    // and one order queued while it was carried
	Orders::RiderSetDown(s, 6, 9, {{10, 32, {7, 0, 9}}});    // only one queued while it was carried
	KT1_CHECK(Orders::TakeRiderOrders(s, aboard, carried).empty());       // not off the transport yet in this step
	lifted = false;
	const auto due = Orders::TakeRiderOrders(s, aboard, carried);
	KT1_CHECK(due.size() == 2 && due[0].unit == 3 && due[0].orders.size() == 2 && due[1].unit == 6);
	KT1_CHECK(due[0].orders[0].command == 10 && due[0].orders[1].command == 15);
	KT1_CHECK(s.riderOrders.empty());
}

KT1_CASE("QFIELD-LOOSE-PACE", "Q-FIELD (FRM-001 R5): a group travels at one common pace, capped, and forms at the goal") {
	using namespace KT1::Core::Formations;
	SpeedValues v;   // SF-FRM-8 values, as FRM-CORE cases K to O
	v.paceFactor = static_cast<Num>(0.8);
	v.aheadShare = static_cast<Num>(0.6);
	v.waitingShare = static_cast<Num>(0.55);
	const Num pace = GroupPace(40, v);
	KT1_CHECK(pace <= static_cast<Num>(40));                                                  // never faster than the slowest
	KT1_CHECK_EQ(PlaceWant(0, false, false, pace, 80, v), pace);                              // a fast member at its place: the common pace
	KT1_CHECK_EQ(PlaceWant(0, false, true, pace, 40, v), pace);                               // the slowest too
	KT1_CHECK(CapOnMove(true, 3, false, pace, 80) && !CapOnMove(true, 1, false, pace, 80));   // capped while travelling, alone free
}

KT1_CASE("FACTORY-FERRY-TRANSFER", "13-029: a gift breaks only the affected rider, transport or factory assignments") {
	Pickup::State s;
	s.factoryFerry = {{1, {11, false}}, {2, {11, true}}, {3, {12, false}}};
	s.factoryRiders = {{11, {4, 5}}, {12, {6}}};
	s.LeaveFactoryFerry(4);
	KT1_CHECK(s.factoryRiders.at(11) == std::vector<int32_t>{5});
	s.LeaveFactoryFerry(2);
	KT1_CHECK(s.factoryFerry.count(2) == 0 && s.factoryFerry.count(1) == 1);
	s.LeaveFactoryFerry(11);
	KT1_CHECK(s.factoryFerry.count(1) == 0 && s.factoryRiders.count(11) == 0);
	KT1_CHECK(s.factoryFerry.at(3).factory == 12 && s.factoryRiders.at(12) == std::vector<int32_t>{6});
	Pickup::Job job;
	job.seq = {{8}, {2}, {7}};
	KT1_CHECK(job.PendingBefore(2) == std::vector<int32_t>({8, 7}));
	KT1_CHECK(job.PendingBefore(9) == std::vector<int32_t>({8, 2, 7}));
}

namespace {
constexpr int32_t MOVE = 10, PATROL = 15, GUARD = 25;
KT1::Core::Rally::KeptOrder At(int32_t cmd, float x, float z) { return {cmd, -1, true, x, 0, z}; }
}

KT1_CASE("FACTORY-FERRY-MOVES", "a unit that waits for the ferry skips the moves its rally begins with; the transport flies them, to the last one") {
	auto r = Pickup::MakeFerryRider(11, {At(MOVE, 1, 2), At(MOVE, 3, 4), At(PATROL, 5, 6), At(MOVE, 7, 8)}, MOVE);
	float x = 0, z = 0;
	KT1_CHECK(r.factory == 11 && r.rest.size() == 2 && r.rest[0].cmd == PATROL && r.rest[1].x == 7.0f);   // a later move stays
	KT1_CHECK(r.Goal(x, z) && x == 3.0f && z == 4.0f);
	r = Pickup::MakeFerryRider(11, {At(PATROL, 5, 6), {GUARD, 40, false}}, MOVE);                          // no move first: nothing skipped
	KT1_CHECK(r.rest.size() == 2 && r.Goal(x, z) && x == 5.0f && z == 6.0f);
	r = Pickup::MakeFerryRider(11, {{GUARD, 40, false}}, MOVE);
	KT1_CHECK(r.rest.size() == 1 && !r.Goal(x, z));
	KT1_CHECK(!Pickup::MakeFerryRider(11, {}, MOVE).Goal(x, z));
}

KT1_CASE("FACTORY-FERRY-WAIT", "the unit waits for its call; a transport lost before it changes nothing, one lost after it, or the set-down, starts the rest") {
	const auto rider = [] { return Pickup::MakeFerryRider(11, {At(MOVE, 1, 2), At(PATROL, 5, 6)}, MOVE); };
	auto r = rider();
	KT1_CHECK(!Pickup::RiderReleased(r, {false, false, true}));     // not called: it waits, whether or not a transport is left
	KT1_CHECK(r.rest.size() == 1);
	KT1_CHECK(!Pickup::RiderReleased(r, {false, false, false, true}));   // its factory is gone or another's, but it still walks off the pad
	KT1_CHECK(Pickup::RiderReleased(r, {false, false, false}));          // and now stands
	r = rider();
	r.called = true;
	KT1_CHECK(!Pickup::RiderReleased(r, {false, true, true}));      // the transport is on its way
	KT1_CHECK(!Pickup::RiderReleased(r, {false, false, true, true}));
	KT1_CHECK(Pickup::RiderReleased(r, {false, false, true}));      // and is lost: the rest, never the skipped move
	KT1_CHECK(r.rest.size() == 1 && r.rest[0].cmd == PATROL);
	r = rider();
	r.called = true;
	KT1_CHECK(!Pickup::RiderReleased(r, {true, false, true}) && r.aboard);   // taken aboard: its load has ended, its ride has not
	KT1_CHECK(!Pickup::RiderReleased(r, {true, false, false}));              // the factory falls meanwhile
	KT1_CHECK(Pickup::RiderReleased(r, {false, false, false}));              // down
}

KT1_CASE("FACTORY-FERRY-WAIT-ENDS", "its owner's order ends the wait; the orders of the exit, and the stop at the set-down, do not") {
	Pickup::FerryRider r;
	KT1_CHECK(Pickup::EndsWait(r, false, false, true));
	KT1_CHECK(!Pickup::EndsWait(r, false, true, true));
	KT1_CHECK(!Pickup::EndsWait(r, false, false, false));
	KT1_CHECK(!Pickup::EndsWait(r, true, false, true));
	r.aboard = true;
	KT1_CHECK(!Pickup::EndsWait(r, false, false, true));
	Pickup::State s;
	s.factoryRiders[11] = {4, 5};
	s.ferryRiders[4] = Pickup::MakeFerryRider(11, {{GUARD, 40, false}, At(PATROL, 5, 6)}, MOVE);
	s.ferryRiders[5].factory = 11;
	Pickup::ForgetFerryTarget(s.ferryRiders, 40);
	KT1_CHECK(s.ferryRiders[4].rest.size() == 1 && s.ferryRiders[4].rest[0].cmd == PATROL);
	s.LeaveFactoryFerry(4);
	KT1_CHECK(s.ferryRiders.count(4) == 0 && s.ferryRiders.count(5) == 1 && s.factoryRiders[11] == std::vector<int32_t>{5});
}

KT1_CASE("FACTORY-FERRY-SHIFT", "an order added with Shift stands behind the wait and the rest; one that replaces them drops it") {
	constexpr int32_t SHIFT = 32, FIGHT = 16;
	Pickup::State s;
	s.ferryRiders[4] = Pickup::MakeFerryRider(11, {At(MOVE, 1, 2), At(PATROL, 5, 6)}, MOVE);
	KT1_CHECK(Pickup::AddBehindWait(s.ferryRiders, 4, false, {FIGHT, SHIFT, {7, 0, 8}}));
	KT1_CHECK(Pickup::AddBehindWait(s.ferryRiders, 4, false, {GUARD, SHIFT, {40}}));
	KT1_CHECK(!Pickup::AddBehindWait(s.ferryRiders, 4, true, {MOVE, SHIFT, {1, 0, 1}}));    // the exit's own
	KT1_CHECK(!Pickup::AddBehindWait(s.ferryRiders, 5, false, {MOVE, SHIFT, {1, 0, 1}}));   // no rider
	auto& r = s.ferryRiders[4];
	float x = 0, z = 0;
	KT1_CHECK(r.Goal(x, z) && x == 1.0f && z == 2.0f);                                      // the ride stays as it was
	KT1_CHECK(!Pickup::RiderReleased(r, {false, false, true}) && r.rest.size() == 1 && r.added.size() == 2);
	KT1_CHECK(!Pickup::RiderReleased(r, {true, false, true}));
	KT1_CHECK(Pickup::AddBehindWait(s.ferryRiders, 4, false, {MOVE, SHIFT, {9, 0, 9}}));    // aboard as well
	KT1_CHECK(Pickup::RiderReleased(r, {false, false, true}));
	KT1_CHECK(r.added.size() == 3 && r.added[0].cmd == FIGHT && r.added[2].params[0] == 9.0f);
	Pickup::ForgetFerryTarget(s.ferryRiders, 40);
	KT1_CHECK(r.added.size() == 2 && r.added[1].cmd == MOVE);
}

KT1_CASE("FACTORY-FERRY-STEP", "Q-PORT11D-A: a transport guarding a factory loads its output, waits while it builds, then goes") {
	using Pickup::FerryStep;
	Pickup::FerryFacts f;
	f.room = 2;
	KT1_CHECK(Pickup::NextFerryStep(f) == FerryStep::Wait);                 // nothing made yet
	f.waiting = 1;
	KT1_CHECK(Pickup::NextFerryStep(f) == FerryStep::Load);
	f.pickingUp = true;
	KT1_CHECK(Pickup::NextFerryStep(f) == FerryStep::Wait);                 // one pickup at a time
	f.pickingUp = false;
	f.waiting = 0;
	f.loaded = 1;
	f.room = 1;
	f.factoryBuilding = true;
	KT1_CHECK(Pickup::NextFerryStep(f) == FerryStep::Wait);                 // room and the factory builds: wait for the next
	f.factoryBuilding = false;
	KT1_CHECK(Pickup::NextFerryStep(f) == FerryStep::Go);                   // the factory is idle: go with what it carries
	f.factoryBuilding = true;
	f.room = 0;
	KT1_CHECK(Pickup::NextFerryStep(f) == FerryStep::Go);                   // full
	f.onTrip = true;
	KT1_CHECK(Pickup::NextFerryStep(f) == FerryStep::Wait);                 // still carrying
	f.loaded = 0;
	f.guarding = true;
	KT1_CHECK(Pickup::NextFerryStep(f) == FerryStep::Back);
}

KT1_CASE("FACTORY-FERRY-GOAL", "Q-PORT11D-A/B: the unload goal is the mean of the riders' goals; one nav cell round it") {
	float x = 0, z = 0;
	KT1_CHECK(!Pickup::MeanGoal({}, x, z));
	KT1_CHECK(Pickup::MeanGoal({{100, 200}, {300, 400}}, x, z) && x == 200.0f && z == 300.0f);
	KT1_CHECK(Pickup::ASSIST_UNLOAD_RADIUS == 8.0f);
}

KT1_CASE("PICKUP-DS178-ONE-PER-TRIP", "DS-000178: a rider ordered aboard again adds no second pickup; a load behind an unload is a new trip") {
	const Pickup::CargoOrder seven{7, true, false}, eight{8, true, false}, move{0, false, false}, unload{0, false, true};
	KT1_CHECK(!Pickup::LoadStands({}, 7));
	KT1_CHECK(Pickup::LoadStands({seven}, 7));
	KT1_CHECK(!Pickup::LoadStands({eight}, 7));                    // another rider's pickup is not its own
	KT1_CHECK(Pickup::LoadStands({seven, eight, move}, 7));         // not only the last order counts
	KT1_CHECK(!Pickup::LoadStands({seven, unload}, 7));             // set down first: the next load is another trip
	KT1_CHECK(Pickup::LoadStands({seven, unload, seven}, 7));       // and that one stands once too
	KT1_CHECK(!Pickup::LoadStands({move}, 0));                      // an order that loads nothing is no pickup of unit 0
}
