/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Pickup and ferry core cases (port-partial-11d): the assisted move's pairing (11-101), a transport joining a ferry
// route (11-079) and the loose-cluster travel of Q-FIELD (FRM-001 R5).

#include <utility>
#include <vector>

#include "Game/KT1/Core/Formations/FormationHold.h"
#include "Game/KT1/Core/Orders/FerryJoin.h"
#include "Game/KT1/Core/Orders/OrdersConfig.h"
#include "Game/KT1/Core/Orders/OneCommand.h"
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
	// PARITY:faf-re CUnitCallTransport.cpp:234-236: under the transport as it flies in, a rider still waits; one that could not come does not
	KT1_CHECK(!Pickup::MayHandOver(true, false) && Pickup::MayHandOver(true, true) && Pickup::MayHandOver(false, false));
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

KT1_CASE("PICKUP-PLACES", "MO10: a walker waits at the pickup point plus twice its attach point's offset, turned to the way from the transport to that point; under a ready transport it goes to the attach point itself (PARITY: faf-re CAiTransportImpl.cpp:700-716, 833-849; CUnitCallTransport.cpp:221-263)") {
	using Place = std::pair<float, float>;
	const Pickup::Kind t1{3.2f, 200, 64};
	Pickup::Member m;
	m.way = Pickup::WALK;
	Pickup::SetAttach(m, 8, 6, t1);
	// facing +z: the engine's right is -x; facing +x: +z
	const Pickup::Facing z{0, 1}, x{1, 0};
	KT1_CHECK(Pickup::WaitPlace(100, 50, z, m, false) == Place(84, 62));
	KT1_CHECK(Pickup::WaitPlace(100, 50, x, m, false) == Place(112, 66));
	KT1_CHECK(Pickup::WaitPlace(100, 50, x, m, true) == Place(100, 50));       // a single attach point: no offset
	// the pickup facing is the way to the point, however near that is, and not the transport's own
	const Pickup::Facing on = Pickup::PickupFacing(99, 50, 100, 50, z);
	KT1_CHECK(on.x == 1 && on.z == 0);
	KT1_CHECK(Pickup::WaitPlace(100, 50, on, m, false) == Place(112, 66));
	const Pickup::Facing there = Pickup::PickupFacing(100, 50, 100, 50, z);
	KT1_CHECK(there.x == 0 && there.z == 1);
	// ready, it came in on x and faces z: the attach point is where the transport has it now
	KT1_CHECK(Pickup::LiftPlace(100, 50, z, m) == Place(92, 56));
	KT1_CHECK(Pickup::LiftPlace(100, 50, x, m) == Place(106, 58));
	const float d = Pickup::BoardDistance(84, 62, 100, 50, z, m);
	KT1_CHECK(d == 10 && t1.Boards(d, true) && !t1.Boards(d, false));
	m.HandedOver();
	KT1_CHECK(Pickup::BoardDistance(84, 62, 100, 50, z, m) == 10);             // the same once handed over
	m.way = Pickup::STAY;
	KT1_CHECK(Pickup::BoardDistance(103, 54, 100, 50, z, m) == 5);             // one that stays: to the transport
	// T1-AIR-TRANS-Z, its outermost point: in reach as it is handed over, and still so with the transport half a turn on
	const Pickup::Kind z1{3.2f, 200, 48};
	m.way = Pickup::WALK;
	Pickup::SetAttach(m, 8.5f, 21, z1);
	const Place at = Pickup::WaitPlace(100, 50, z, m, false);
	const auto off = [&](Pickup::Facing f) { return Pickup::BoardDistance(at.first, at.second, 100, 50, f, m); };
	KT1_CHECK(z1.Boards(off(z), true) && !z1.Boards(off({0, -1}), true));
	m.HandedOver();
	KT1_CHECK(z1.Boards(off(z), true) && z1.Boards(off({0, -1}), true) && off(z) == off({0, -1}));
	m.way = Pickup::WALK;
	Pickup::SetAttach(m, 62, 0, t1);                                           // too far out to be lifted from: the middle
	KT1_CHECK(Pickup::WaitPlace(100, 50, z, m, false) == Place(100, 50) && Pickup::LiftPlace(100, 50, z, m) == Place(100, 50));
}

KT1_CASE("PICKUP-HEAVY-FIRST", "MO10: one command's riders go heaviest first, then nearest; those of earlier commands keep their places before them (PARITY: faf-re CUnitLoadUnits.cpp:74-125, 377-399; CAiTransportImpl.cpp:1394-1404)") {
	std::vector<Pickup::Member> seq(5);
	for (int i = 0; i < 5; ++i) seq[i].unit = i;
	const float mass[] = {12, 1, 42, 115.5f, 42}, dist2[] = {0, 0, 90, 500, 10};
	Pickup::HeavyFirst(seq, {4, 3, 2, 1}, [&](int32_t u) { return Pickup::Weight{mass[u], dist2[u]}; });
	std::vector<int32_t> order;
	for (const Pickup::Member& m : seq) order.push_back(m.unit);
	KT1_CHECK(order == std::vector<int32_t>({0, 3, 4, 2, 1}));
}

namespace { constexpr int32_t T = 9, OTHER = 10, FRAME = 300; }   // PICKUP-ONE-COMMAND: transports, step
KT1_CASE("PICKUP-ONE-COMMAND", "MO10: the riders sorted together are those of one command, not of one game step (PARITY: faf-re IAiCommandDispatchImpl.cpp:522-550, CUnitLoadUnits.cpp:377-399)") {
	Pickup::Batch b;
	const auto join = [&](int32_t unit, int32_t t = T, int32_t frame = FRAME) {
		std::vector<int32_t>& riders = b.Of(t, frame, Orders::OneCommand::Now());
		riders.push_back(unit);
		return riders;
	};
	using Riders = std::vector<int32_t>;
	{
		const Orders::OneCommand one;
		KT1_CHECK(join(1) == Riders{1});
		KT1_CHECK(join(5, OTHER) == Riders{5});
		KT1_CHECK(join(2) == Riders({1, 2}));
		{
			const Orders::OneCommand inner;   // an order given in answer to this one
			KT1_CHECK(Orders::OneCommand::Now() != 0);
		}
		KT1_CHECK(join(3) == Riders({1, 2, 3}));   // and this one goes on
	}
	{
		const Orders::OneCommand two;              // the same step, another command
		KT1_CHECK(join(4) == Riders{4});
		KT1_CHECK(join(6, T, FRAME + 1) == Riders{6});
	}
	{
		const Orders::OneCommand array;            // several orders to several units, given unit by unit: one load for each transport
		for (const int32_t u : {11, 12}) for (const int32_t t : {T, OTHER}) join(u, t);
		KT1_CHECK(join(13) == Riders({11, 12, 13}) && join(13, OTHER) == Riders({11, 12, 13}));
	}
	KT1_CHECK_EQ(Orders::OneCommand::Now(), 0u);
	KT1_CHECK(join(7) == Riders{7});               // orders to one unit each: every one is a command
	KT1_CHECK(join(8) == Riders{8});
	KT1_CHECK(b.Of(T, FRAME, 0).empty());          // the plan made again later sorts nobody
}

KT1_CASE("PICKUP-FRESH-LOAD", "MO10: a load order that is not queued ends the earlier load; its own riders join each other (PARITY: faf-re Sim.cpp:3409-3412, CUnitLoadUnits.cpp:293-325, CAiTransportImpl.cpp:724-730)") {
	Pickup::Batch b;
	const auto ends = [&](int32_t unit, bool queued = false, bool route = false) {
		std::vector<int32_t>& riders = b.Of(9, 300, Orders::OneCommand::Now());
		const bool out = Pickup::EndsEarlierLoad(queued, route, riders.empty());
		riders.push_back(unit);
		return out;
	};
	{
		const Orders::OneCommand one;
		KT1_CHECK(ends(1) && !ends(2) && !ends(3));
	}
	{
		const Orders::OneCommand two;                  // the same step: the second command ends the first one's load
		KT1_CHECK(ends(4) && !ends(5));
	}
	KT1_CHECK(ends(6) && ends(7));                     // to one unit each: each ends the one before
	KT1_CHECK(!ends(8, true) && !ends(8, false, true));   // with Shift, or called by its ferry route: it joins
}

KT1_CASE("PICKUP-QUEUED-LOAD", "MO10: a queued load waits until each of its riders has come to it, then the heaviest fit (PARITY: faf-re CUnitLoadUnits.cpp:535-558, 377-399, 404-435)") {
	using Riders = std::vector<int32_t>;
	Pickup::Job job;
	const auto add = [&job](int32_t unit, int32_t batch) {
		Pickup::Member m;
		m.unit = unit;
		m.waits = batch > 0;
		m.batch = batch;
		job.seq.push_back(m);
	};
	add(1, 0);                                         // has its place
	KT1_CHECK_EQ(job.NextBatch(), 1);
	for (const int32_t u : {2, 3, 4}) add(u, 1);
	KT1_CHECK_EQ(job.NextBatch(), 2);
	KT1_CHECK(job.BatchOf({2, 3}) == 1 && job.BatchOf({}) == 2);
	KT1_CHECK(job.BatchOf({1}) == 2 && job.BatchOf({1, 4}) == 1);   // 1 came by the part of an array of orders that was not queued
	add(5, 2);
	KT1_CHECK(job.Placed() == Riders{1} && job.PendingBefore(9) == Riders{1});   // the others hold no place yet
	Riders there{2, 4, 5};                             // 2 was idle; 3 still has orders of its own
	const auto ready = [&there](int32_t u) { return std::find(there.begin(), there.end(), u) != there.end(); };
	KT1_CHECK(job.ReadyLoad(2, ready).empty() && job.ReadyLoad(4, ready).empty());
	KT1_CHECK(job.ReadyLoad(5, ready) == Riders{5});   // another command's: it asks for its own riders only
	KT1_CHECK(job.ReadyLoad(1, ready).empty() && job.ReadyLoad(9, ready).empty());
	KT1_CHECK(!job.Of(2)->OrdersDone(true) && job.Of(2)->waits);   // an empty queue is not its turn
	Pickup::Job dead = job;
	there.push_back(3);                                // the heavy one comes last
	const Riders load = job.ReadyLoad(2, ready);
	KT1_CHECK(load == Riders({2, 3, 4}));
	for (const int32_t u : load) job.Of(u)->waits = false;
	Pickup::HeavyFirst(job.seq, load, [](int32_t u) { return Pickup::Weight{u == 3 ? 42.0f : 1.0f, static_cast<float>(u)}; });
	KT1_CHECK(job.Placed() == Riders({1, 3, 2, 4}));   // 5 still waits
	KT1_CHECK(job.ReadyLoad(2, ready).empty());        // once
	// 3 dies while the others wait: they are not held up
	there = {2, 4};
	std::erase_if(dead.seq, [](const Pickup::Member& m) { return m.unit == 3; });
	KT1_CHECK(dead.ReadyLoad(2, ready) == Riders({2, 4}));
}

KT1_CASE("PICKUP-ONTO-FRONT", "MO10: a load order at the front of a rider's queue stands until the rider is aboard, the engine runs one that is not in a load (PARITY: faf-re CUnitCallTransport.cpp:217-219)") {
	using Pickup::AtFront;
	using Pickup::OntoFront;
	KT1_CHECK(AtFront({true, false, true, true}) == OntoFront::Stand);
	KT1_CHECK(AtFront({true, false, true, false}) == OntoFront::Leave);
	KT1_CHECK(AtFront({true, false, false, false}) == OntoFront::Engine);    // put there by an insert: the engine boards it
	KT1_CHECK(AtFront({true, true, false, false}) == OntoFront::Engine);     // aboard: the engine ends it
	KT1_CHECK(AtFront({false, false, false, false}) == OntoFront::Engine);   // no pickup values, another team's, an aircraft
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

KT1_CASE("FERRY-RIDER-ADDED", "MO11: an order with Shift to a rider that is being collected waits behind what is kept for it") {
	Orders::State s;
	Orders::AddRiderOrder(s, 3, 9, {10, 32, {1, 0, 2}});     // sent straight aboard: nothing was kept
	Orders::KeepRiderOrders(s, 4, 9, {{10, 32, {3, 0, 4}}});
	Orders::AddRiderOrder(s, 4, 9, {15, 32, {5, 0, 6}});
	KT1_CHECK_EQ(s.riderOrders.size(), 2u);
	Orders::RiderSetDown(s, 3, 9, {});
	Orders::RiderSetDown(s, 4, 9, {});
	const auto due = Orders::TakeRiderOrders(s, [](int, int) { return false; }, [](int) { return false; });
	KT1_CHECK(due.size() == 2 && due[0].orders.size() == 1 && due[1].orders.size() == 2);
	KT1_CHECK(due[0].orders[0].command == 10 && due[1].orders[0].command == 10 && due[1].orders[1].command == 15);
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

KT1_CASE("FERRY-FACTORY-UPGRADED", "the ferry of a factory, those who wait for it and orders that name it go on to its upgrade") {
	Pickup::State s;
	s.factoryFerry = {{1, {11, true}}, {3, {12, false}}};
	s.factoryRiders = {{11, {4, 5}}, {12, {6}}};
	s.ferryRiders[4].factory = 11;
	s.ferryRiders[4].hasGoal = true;
	s.ferryRiders[4].gx = 9;
	s.ferryRiders[6].factory = 12;
	s.ferryRiders[6].rest = {{25, 11, false}, {25, 7, false}};
	s.ferryRiders[6].added = {{25, 32, {11}}, {10, 32, {11, 0, 2}}};
	s.ferryRiders[8].factory = 12;
	const auto carry = s.CarryFerry(11);
	s.LeaveFactoryFerry(11);                              // what the old factory's death does
	s.ferryRiders.erase(4);
	Pickup::ForgetFerryTarget(s.ferryRiders, 11);
	s.RestoreFerry(carry, 11, 21);
	KT1_CHECK(s.factoryFerry.at(1).factory == 21 && s.factoryFerry.at(1).onTrip && s.factoryFerry.at(3).factory == 12);
	KT1_CHECK(s.factoryRiders.at(21) == std::vector<int32_t>({4, 5}) && s.factoryRiders.at(12) == std::vector<int32_t>{6} && s.factoryRiders.count(11) == 0);
	KT1_CHECK(s.ferryRiders.at(4).factory == 21 && s.ferryRiders.at(4).gx == 9 && s.ferryRiders.at(6).factory == 12 && s.ferryRiders.at(8).factory == 12);
	KT1_CHECK(s.ferryRiders.at(6).rest.size() == 2 && s.ferryRiders.at(6).rest[0].target == 21 && s.ferryRiders.at(6).rest[1].target == 7);
	KT1_CHECK(s.ferryRiders.at(6).added.size() == 2 && s.ferryRiders.at(6).added[0].params[0] == 21 && s.ferryRiders.at(6).added[1].params[0] == 11);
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

KT1_CASE("FERRY-FIRST-COME", "a rider told to board keeps its place behind those called and those standing at the beacon") {
	using Order = std::vector<int32_t>;
	KT1_CHECK((Pickup::BoardingOrder({}, {}, 7) == Order{7}));
	KT1_CHECK((Pickup::BoardingOrder({}, {3}, 7) == Order{3, 7}));                  // L22162: unit 3 stood at the beacon and was left behind
	KT1_CHECK((Pickup::BoardingOrder({5, 6}, {3}, 7) == Order{5, 6, 3, 7}));
	KT1_CHECK_EQ(Pickup::BoardingOrder({1, 5, 2}, {3}, 6).size(), size_t(5));       // L22247: three on their way and the first: no fourth place for 6
	KT1_CHECK((Pickup::BoardingOrder({5, 7}, {7, 5, 3}, 7) == Order{5, 3, 7}));     // named once, itself last
	// FERRY-E1 at 10 steps a second: 1 and 2 stand there and the route has not looked yet, so 3 stands with them
	KT1_CHECK(Pickup::StandsWithEarlier({1, 2}, {}, {1, 2, 3}, 3));
	KT1_CHECK(!Pickup::StandsWithEarlier({}, {}, {3}, 3));                          // nobody before it: straight aboard (UI-GAP-024 case I)
	KT1_CHECK(!Pickup::StandsWithEarlier({3}, {}, {3}, 3));                         // only itself
	KT1_CHECK(!Pickup::StandsWithEarlier({1, 2}, {1, 2}, {1, 2, 3}, 3));            // both are called already
	KT1_CHECK(!Pickup::StandsWithEarlier({1}, {}, {3}, 3));                         // 1 does not fit on this trip: it holds nobody back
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

KT1_CASE("FACTORY-FERRY-OWN-STEP", "MO11: the step to a guard's place, put ahead of the guard, is no order of the player's") {
	constexpr int INTERNAL = 8, SHIFT = 32;
	KT1_CHECK(Pickup::OwnStep(false, true, {0, 10, INTERNAL, 1568, 28, 2048}, INTERNAL));      // L21981
	KT1_CHECK(Pickup::OwnStep(true, false, {5}, INTERNAL));
	KT1_CHECK(!Pickup::OwnStep(false, true, {0, 10, SHIFT, 1568, 28, 2048}, INTERNAL));       // a player's insert
	KT1_CHECK(!Pickup::OwnStep(false, true, {0, 10}, INTERNAL));
	KT1_CHECK(!Pickup::OwnStep(false, false, {0, 10, INTERNAL}, INTERNAL));                   // a move to a place at x 8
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

KT1_CASE("PICKUP-ABOARD-STOP", "L21777: the Stop of a unit already aboard does not take it out of the load it has just joined") {
	KT1_CHECK(!Pickup::LeavesLoad(true, false, false, false, true));    // AttachUnit's Stop to a working builder
	KT1_CHECK(Pickup::LeavesLoad(false, false, false, false, true));    // the same Stop on the ground: it leaves
	KT1_CHECK(Pickup::LeavesLoad(false, false, false, false, false));   // another order, replacing the queue
	KT1_CHECK(!Pickup::LeavesLoad(false, false, false, true, false));   // a queued order: it still boards
	KT1_CHECK(Pickup::LeavesLoad(false, false, false, true, true));     // Stop or Remove counts however given
	KT1_CHECK(!Pickup::LeavesLoad(false, true, false, false, true));    // the pickup's own walk orders
	KT1_CHECK(!Pickup::LeavesLoad(false, false, true, false, false));   // a state toggle
}
