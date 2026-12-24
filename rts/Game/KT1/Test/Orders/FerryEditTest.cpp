/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders/FerryEdit.h: a point of a ferry route dragged or deleted (MO11).

#include "../KT1Test.h"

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
	SetFerryPoints(r, *EditedFerryPoints(r, Remove(3)));
	KT1_CHECK(r.ex == 20 && r.ez == 21 && r.via == Points({10, 0, 11}));
	SetFerryPoints(r, *EditedFerryPoints(r, Remove(1)));
	KT1_CHECK(r.ex == 20 && r.via.empty());
	KT1_CHECK(EditedFerryPoints(r, Remove(1)) == Points{});   // the beacon alone: the caller ends the route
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

KT1_CASE("INPUT-FERRY-NODE", "MO11: a ferry route's point is taken before a queued order at the same place, whichever is found first; out of reach neither is") {
	using KT1::Core::Input::NodePick;
	NodePick a{10.0f};
	KT1_CHECK(a.Takes(3) && a.Takes(3, true) && !a.Takes(3) && !a.Takes(2.5f));
	NodePick b{10.0f};
	KT1_CHECK(b.Takes(3, true) && !b.Takes(3) && b.Takes(1));
	NodePick c{10.0f};
	KT1_CHECK(!c.Takes(10.5f, true) && !c.Takes(11) && c.Takes(10) && !c.Takes(10));
}
