/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders/FerryEdit.h: a point of a ferry route dragged or deleted (MO11).

#include "../KT1Test.h"

#include <array>
#include <vector>

#include "Game/KT1/Core/Input/Queue.h"
#include "Game/KT1/Core/Orders/FerryEdit.h"
#include "Game/KT1/Core/Orders/FerryJoin.h"
#include "Game/KT1/Core/Orders/OrdersConfig.h"

using namespace KT1::Core::Orders;

namespace {

using Points = std::vector<float>;

FerryRoute Route() {   // beacon, then A, B and the end C
	FerryRoute r;
	r.active = true;
	r.marker = 42;
	r.via = {10, 0, 11, 20, 0, 21};
	r.ex = 30; r.ez = 31;
	return r;
}
FerryPointEdit Move(int place) { return {place, false, {70, 7, 71}}; }
FerryPointEdit Remove(int place) { return {place, true, {}}; }

} // namespace

KT1_CASE("FERRY-POINT-EDIT", "MO11: any point after the beacon moves or goes; the last one left is the end (PARITY: faf-re UiRuntimeTypes.cpp:21189-21200, 21744-21763)") {
	FerryRoute r = Route();
	KT1_CHECK(EditedFerryPoints(r, Move(1)) == Points({70, 7, 71, 20, 0, 21, 30, 0, 31}));
	KT1_CHECK(EditedFerryPoints(r, Move(3)) == Points({10, 0, 11, 20, 0, 21, 70, 7, 71}));
	KT1_CHECK(EditedFerryPoints(r, Remove(2)) == Points({10, 0, 11, 30, 0, 31}));
	KT1_CHECK(!EditedFerryPoints(r, Move(4)) && !EditedFerryPoints(r, Move(0)) && !EditedFerryPoints(r, Remove(-1)));
	const std::array<float, 3> beacon = {5, 0, 6};
	SetFerryPoints(r, *EditedFerryPoints(r, Remove(3)), beacon);
	KT1_CHECK(r.ex == 20 && r.ez == 21 && r.via == Points({10, 0, 11}));
	SetFerryPoints(r, *EditedFerryPoints(r, Remove(1)), beacon);
	KT1_CHECK(r.ex == 20 && r.via.empty() && !r.single);
}

KT1_CASE("FERRY-POINT-SINGLE", "MO11: with its other points deleted a route stays, and sets down at the beacon (PARITY: faf-re CUnitFerryTask.cpp:600-601, 727, 772-800)") {
	FerryRoute r = Route();
	r.via.clear();
	SetFerryPoints(r, *EditedFerryPoints(r, Remove(1)), {5, 1, 6});
	KT1_CHECK(r.active && r.single && r.marker == 42 && r.ex == 5 && r.ey == 1 && r.ez == 6 && r.via.empty());
	KT1_CHECK(FerryPoints(r).empty() && !EditedFerryPoints(r, Move(1)) && !EditedFerryPoints(r, Remove(1)));
	// its beacon dragged: what is on its way to be set down there goes along, a trip to a deleted end does not
	KT1_CHECK(EditedFerryTrip(Points({5, 1, 6}), Points({5, 1, 6}), Move(1)) == Points({70, 7, 71}));
	KT1_CHECK(!EditedFerryTrip(Points({30, 0, 31}), Points({5, 1, 6}), Move(1)));
	// a transport that joins it has the same; a further ferry order makes it a route again, with no point where the beacon is
	State s;
	s.Init(64, 1, 1024.0f, 1024.0f, OrdersConfig{});
	s.Track(3, 1);
	FerryRoute& own = s.ferry[s.SlotOf(3)];
	JoinRoute(own, r);
	KT1_CHECK(own.single && own.ex == 5);
	s.ferryUnits.Insert(3);
	SetFerryDestination(s, 42, 80, 0, 81, true);
	KT1_CHECK(!own.single && own.via.empty() && own.ex == 80);
	SetFerryDestination(s, 42, 90, 0, 91, true);
	KT1_CHECK(own.via == Points({80, 0, 81}) && own.ex == 90);
}

KT1_CASE("FERRY-BEACON-LEGS", "MO11: a dragged beacon goes to its place between two legs, not in the middle of one (PARITY: faf-re CUnitFerryTask.cpp:976-1002)") {
	using Order = FerryOrderFact;
	using enum FerryOrderFact::Kind;
	KT1_CHECK_EQ(FerryLegOf({}, false), LEG_NONE);
	KT1_CHECK_EQ(FerryLegOf({}, true), LEG_LOAD);
	KT1_CHECK_EQ(FerryLegOf(std::vector<Order>{{Other, false, 7}, {Drop, false, 8}}, false), 7);
	// the set-down gives itself an order for each unit, with new tags; the engine's own steps are no leg either
	KT1_CHECK_EQ(FerryLegOf(std::vector<Order>{{Drop, true, 21}, {Drop, false, 8}}, false), LEG_DROP);
	KT1_CHECK_EQ(FerryLegOf(std::vector<Order>{{Drop, true, 22}}, false), LEG_DROP);
	KT1_CHECK_EQ(FerryLegOf(std::vector<Order>{{Load, true, 23}}, true), LEG_LOAD);
	KT1_CHECK_EQ(FerryLegOf(std::vector<Order>{{Other, true, 24}, {Other, false, 7}}, false), 7);
	// the pickup order and the load after it are one leg: the beacon does not go from one to the other
	const auto leg = [](CommandKind k, bool internal, int32_t tag) { return FerryLegOf(std::vector<Order>{{FerryOrderKind(k), internal, tag}}, false); };
	KT1_CHECK_EQ(leg(CustomKind(CUSTOM_PICKUP), false, 31), LEG_LOAD);
	KT1_CHECK_EQ(leg(CommandKind::LoadUnits, true, 32), LEG_LOAD);
	KT1_CHECK(leg(CommandKind::UnloadUnits, false, 33) == LEG_DROP && leg(CommandKind::UnloadUnit, true, 34) == LEG_DROP && leg(CommandKind::Move, false, 35) == 35);

	State s;
	s.Init(64, 1, 1024.0f, 1024.0f, OrdersConfig{});
	using Legs = std::vector<FerryLeg>;
	KT1_CHECK(FerryMoveOf(s, 42) == nullptr);
	DragFerryBeacon(s, 42, {70, 7, 71}, Legs{{3, 7}});
	const auto due = [&](const Legs& now) { return FerryMoveDue(*FerryMoveOf(s, 42), now); };
	KT1_CHECK(!due({{3, 7}}));
	KT1_CHECK(due({{3, LEG_DROP}}) && due({{3, 9}}) && due({{3, LEG_NONE}}));   // the next leg, or none
	KT1_CHECK(due({{3, 7}, {4, 5}}));                    // another transport has come to the route
	DragFerryBeacon(s, 42, {80, 8, 81}, Legs{{3, LEG_DROP}});   // dragged again on the way: the new place, the first drag's leg
	KT1_CHECK(s.ferryMoves.size() == 1 && FerryMoveOf(s, 42)->x == 80 && FerryMoveOf(s, 42)->z == 81 && due({{3, LEG_DROP}}));
	KeepFerryLeg(s, 42, {3, 12});                        // the point it flies to was dragged: a new order, the same leg
	KT1_CHECK(!due({{3, 12}}) && due({{3, 7}}));
	ForgetFerryUnit(s, 42);                              // the beacon goes
	KT1_CHECK(s.ferryMoves.empty());
	DragFerryBeacon(s, 42, {70, 7, 71}, Legs{{3, LEG_NONE}});   // it waits, on no leg: at once
	KT1_CHECK(due({{3, LEG_NONE}}));

	// any one transport between two legs is enough, another may be loading; one that only assists does not count
	// (PARITY: faf-re CUnitFerryTask.cpp:233-240, 269-295, 972-1002)
	s.ferryMoves.clear();
	DragFerryBeacon(s, 42, {70, 7, 71}, Legs{{3, LEG_LOAD}, {4, 9}});
	KT1_CHECK(!due({{3, LEG_LOAD}, {4, 9}}) && due({{3, LEG_LOAD}, {4, LEG_NONE}}));
	for (const int t : {3, 4, 5, 6}) {
		s.Track(t, 1);
		s.ferryUnits.Insert(t);
		s.ferry[s.SlotOf(t)] = FerryRoute{};
		s.ferry[s.SlotOf(t)].active = true;
		s.ferry[s.SlotOf(t)].marker = t == 6 ? 7 : 42;
		s.ferry[s.SlotOf(t)].helper = t == 5;
	}
	KT1_CHECK(FerryMovers(s, 42) == std::vector<UnitId>({3, 4}));
}

KT1_CASE("FERRY-POINT-TRIP", "MO11: a point still ahead moves in the trip under way, a flown one does not (PARITY: faf-re CUnitFerryTask.cpp:736-738, 849-850)") {
	const Points route = FerryPoints(Route());
	const Points toB = {20, 0, 21, 30, 0, 31}, toC = {30, 0, 31};
	KT1_CHECK(EditedFerryTrip(route, route, Move(1)) == Points({70, 7, 71, 20, 0, 21, 30, 0, 31}));
	KT1_CHECK(EditedFerryTrip(toB, route, Move(3)) == Points({20, 0, 21, 70, 7, 71}));
	KT1_CHECK(EditedFerryTrip(toC, route, Move(3)) == Points({70, 7, 71}));   // the flight to the drop too (CUnitUnloadUnits.cpp:284)
	KT1_CHECK(!EditedFerryTrip(toB, route, Move(1)) && !EditedFerryTrip(toC, route, Move(2)));
	KT1_CHECK(!EditedFerryTrip({}, route, Move(3)));
	// deleted: not the leg it is on, but a later one; the point before the deleted end takes the drop
	KT1_CHECK(!EditedFerryTrip(toB, route, Remove(2)));
	KT1_CHECK(EditedFerryTrip(toB, route, Remove(3)) == Points({20, 0, 21}));
	KT1_CHECK(EditedFerryTrip(route, route, Remove(2)) == Points({10, 0, 11, 30, 0, 31}));
	// it still flies to the deleted B: the end behind it goes on being the end
	const Points left = {10, 0, 11, 30, 0, 31};
	KT1_CHECK(EditedFerryTrip(toB, left, Move(2)) == Points({20, 0, 21, 70, 7, 71}));
	KT1_CHECK(!EditedFerryTrip(toB, left, Move(1)));
	// the end was extended while this trip was on its drop leg: it drops at a point in the middle now, and that one moves
	KT1_CHECK(EditedFerryTrip(toB, Points({10, 0, 11, 20, 0, 21, 30, 0, 31, 40, 0, 41}), Move(3)) == Points({20, 0, 21, 70, 7, 71}));
	// a route that visits a place twice: the later one is ahead
	const Points twice = {10, 0, 11, 20, 0, 21, 10, 0, 11};
	KT1_CHECK(!EditedFerryTrip(Points({10, 0, 11}), twice, Move(1)));
	KT1_CHECK(EditedFerryTrip(Points({10, 0, 11}), twice, Move(3)) == Points({70, 7, 71}));
}

KT1_CASE("FERRY-POINT-UNLOAD", "MO11: once the unload has begun it stays where it is (PARITY: faf-re CUnitFerryTask.cpp:736-738)") {
	FerryRoute r = Route();
	r.trip = {1, 2};
	KT1_CHECK(!FerryUnloadBegun(r, 2, 300, 0, 32));
	KT1_CHECK(FerryUnloadBegun(r, 1, 300, 0, 32));   // a unit is down
	KT1_CHECK(FerryUnloadBegun(r, 2, 0, 32, 32));    // at the drop
}

KT1_CASE("FERRY-POINT-SPOT", "MO11: the end of a route can be dragged while its transport flies to the spot found for several units (PARITY: faf-re CUnitUnloadUnits.cpp:284)") {
	constexpr CommandKind FLY = CommandKind::Move, ONE = CommandKind::UnloadUnit, ALL = CommandKind::UnloadUnits;
	using Queue = std::vector<FerryQueued>;
	const Points route = FerryPoints(Route());
	const FerryTripQueue lone = ReadFerryTrip(Queue{{ONE, false, {30, 0, 31}}});
	KT1_CHECK(lone.dropping && lone.drop == Points({30, 0, 31}) && lone.spot[0] == 30);
	// the set-down of several has pushed its own unload to the front
	const FerryTripQueue several = ReadFerryTrip(Queue{{ONE, true, {33, 0, 36}}, {ALL, false, {30, 0, 31}}, {FLY, false, {1, 0, 2}}});
	KT1_CHECK(several.dropping && several.moves.empty() && several.drop == Points({30, 0, 31}) && several.spot[0] == 33 && several.spot[2] == 36);
	KT1_CHECK(EditedFerryTrip(several.drop, route, Move(3)) == Points({70, 7, 71}));
	KT1_CHECK(!EditedFerryTrip(Points({33, 0, 36}), route, Move(3)));   // the spot is no point of the route
	const FerryTripQueue flying = ReadFerryTrip(Queue{{FLY, true, {4, 0, 4}}, {FLY, false, {20, 0, 21}}, {ALL, false, {30, 0, 31}}});
	KT1_CHECK(!flying.dropping && flying.moves == Points({20, 0, 21}) && flying.drop == Points({30, 0, 31}));
	KT1_CHECK(ReadFerryTrip({}).drop.empty() && !ReadFerryTrip({}).dropping);
}

KT1_CASE("FERRY-POINT-SPOTS", "MO11: a rider keeps the beacon place it set out for (PARITY: faf-re CUnitWaitForFerryTask.cpp:209-228)") {
	State s;
	s.Init(64, 1, 1024.0f, 1024.0f, OrdersConfig{});
	const std::vector<UnitId> early = {3, 4}, all = {3, 4, 5};
	KeepFerrySpots(s, 42, early, 100, 1, 200);
	KeepFerrySpots(s, 42, all, 300, 2, 400);           // a second drag: 5 set out between the two
	KT1_CHECK(FerrySpotOf(s, 3, 42)->x == 100 && FerrySpotOf(s, 4, 42)->z == 200 && FerrySpotOf(s, 5, 42)->x == 300);
	KT1_CHECK(FerrySpotOf(s, 3, 7) == nullptr);        // another beacon
	DropFerrySpot(s, 3);                               // ordered to the beacon again
	KT1_CHECK(FerrySpotOf(s, 3, 42) == nullptr && FerrySpotOf(s, 4, 42) != nullptr);
	ForgetFerryUnit(s, 4);
	KT1_CHECK(s.ferrySpots.size() == 1);
	ForgetFerryUnit(s, 42);                            // the beacon goes
	KT1_CHECK(s.ferrySpots.empty());
}

KT1_CASE("FERRY-ENDS", "any order that takes the transport elsewhere ends its ferry; loads, switches, a pause and a guard that joins a ferry do not") {
	using K = CommandKind;
	for (const K kind: {K::Stop, K::Move, K::Patrol, K::Fight, K::AMove, K::Attack, K::Guard, K::GuardGround, K::LoadOnto, K::UnloadUnit, K::UnloadUnits})
		KT1_CHECK_MSG(EndsFerryRoute(kind, false, FerryJoin::None, true), CommandKindName(kind));
	for (const K kind: {K::LoadUnits, K::Pickup, K::Ferry, K::Wait, K::Remove, K::Insert, K::FireState, K::GameFireState, K::SelfDestruct, K::Toggle})
		KT1_CHECK_MSG(!EndsFerryRoute(kind, false, FerryJoin::None, true), CommandKindName(kind));
	KT1_CHECK(!EndsFerryRoute(K::Guard, false, FerryJoin::Marker, true) && !EndsFerryRoute(K::Guard, false, FerryJoin::Transport, true));
	KT1_CHECK(EndsFerryRoute(K::Stop, true, FerryJoin::None, true) && EndsFerryRoute(K::Move, true, FerryJoin::None, true));   // as before
	KT1_CHECK(!EndsFerryRoute(K::Guard, true, FerryJoin::None, true) && !EndsFerryRoute(K::UnloadUnits, true, FerryJoin::None, true));   // a rule's own step
	for (const K kind: {K::Attack, K::AreaAttack, K::ManualFire})
		KT1_CHECK_MSG(!EndsFerryRoute(kind, false, FerryJoin::None, false), CommandKindName(kind));   // no gun: the order is refused
	KT1_CHECK(EndsFerryRoute(K::AMove, false, FerryJoin::None, false));
}

KT1_CASE("FERRY-HELD", "UI-GAP-024 v6 R8: loads with Shift wait behind the ferry order, those of one command together (PARITY: faf-re CUnitCallTransport.cpp:202-213)") {
	State s;
	s.Init(64, 1, 1024.0f, 1024.0f, OrdersConfig{});
	const auto slot = s.Track(9, 1);
	s.ferryUnits.Insert(9);
	FerryRoute& r = s.ferry[slot];
	r = Route();
	const std::vector<UnitId> none, first = {3}, second = {5};
	HoldFerryLoad(r, 3, none);
	HoldFerryLoad(r, 4, first);       // of the same command
	HoldFerryLoad(r, 5, none);        // the next command
	HoldFerryLoad(r, 6, second);
	KT1_CHECK(r.held.size() == 4 && r.held[0].load == r.held[1].load && r.held[2].load == r.held[3].load && r.held[1].load != r.held[2].load);
	KT1_CHECK(HoldsFerryLoad(r, 6) && !HoldsFerryLoad(r, 7));
	ForgetFerryUnit(s, 3);                                                   // a dead unit's id can be taken again
	KT1_CHECK(r.held.size() == 3 && !HoldsFerryLoad(r, 3));
	HoldFerryLoad(r, 5, none);        // it had another order, and comes again: behind the rest, once
	KT1_CHECK(r.held.size() == 3 && r.held.back().unit == 5 && r.held.back().load > r.held[1].load);
	r.active = false;
	KT1_CHECK(!HoldsFerryLoad(r, 6));
}

KT1_CASE("INPUT-FERRY-NODE", "MO11: a ferry route's point is taken before a queued order at the same place, whichever is found first; out of reach neither is") {
	using KT1::Core::Input::NodePick;
	NodePick a{10.0f};
	KT1_CHECK(a.Takes(3) && a.Takes(3, true) && !a.Takes(3) && !a.Takes(2.5f));
	NodePick b{10.0f};
	KT1_CHECK(b.Takes(3, true) && !b.Takes(3) && b.Takes(1));
	NodePick c{10.0f};
	KT1_CHECK(!c.Takes(10.5f, true) && !c.Takes(11) && c.Takes(10) && !c.Takes(10));
}
