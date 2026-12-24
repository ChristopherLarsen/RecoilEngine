/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Exp/Carry core cases (SPC-015 v12): carriers that build, their slots and their launch pace.

#include <cstdint>
#include <optional>
#include <vector>

#include "Game/KT1/Core/Carry/CarryState.h"
#include "Game/KT1/Core/Exp/ExpState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
namespace CY = KT1::Core::Carry;
namespace EX = KT1::Core::Exp;
}

KT1_CASE("V19-ROLL-OFF-SIDE", "a finished build is set down ahead of its maker (UEL0401_script.lua:217-221); astern of one flagged so (UAS0401_script.lua:190-196)") {
	KT1_CHECK(KT1::Core::Exp::RollOffAlong(40.0f, false) == 40.0f && KT1::Core::Exp::RollOffAlong(40.0f, true) == -40.0f);
}

KT1_CASE("V19-GIVEN-FACTORY-JOB", "an owner change takes the maker off the books; the kept product is entered again (lua/SimUtils.lua:508-543)") {
	KT1::Core::Exp::State s;
	s.BuildStarted(21, 5, false);
	s.BuildStarted(22, 5, true);
	s.UnitGone(5);
	s.UnitGone(21);
	KT1_CHECK(!s.LostWithJob(21, 5, true));
	s.BuildStarted(21, 5, false);
	KT1_CHECK(s.LostWithJob(21, 5, true) && !s.LostWithJob(22, 5, true));
}

KT1_CASE("V19-MOBILE-FACTORY-JOB", "an unfinished product goes with its mobile factory's job (UEL0401_script.lua:103-111); a finished one, a repair target and another maker's stay") {
	KT1::Core::Exp::State s;
	s.BuildStarted(21, 5, false);
	s.BuildStarted(22, 5, true);
	KT1_CHECK(s.LostWithJob(21, 5, true) && s.LostWithJob(22, 5, true));
	KT1_CHECK(!s.LostWithJob(21, 5, false) && !s.LostWithJob(23, 5, true) && !s.LostWithJob(21, 6, true));
}

KT1_CASE("CARRIER-SLOTS", "storage 2, one stored and one building leave no place in the hold for another finished aircraft; the finish releases it") {
	CY::State carry;
	carry.defs.resize(2);
	carry.defs[1].storage = 2.0f;
	carry.stored[5] = {20};
	EX::State s;
	KT1_CHECK(s.FreeAfterBuilds(5, carry.FreePlaces(5, 1)) == 1.0f);
	s.BuildStarted(21, 5, true);
	KT1_CHECK(s.building.at(5) == 1 && s.underBy.at(21) == 5);
	KT1_CHECK(s.FreeAfterBuilds(5, carry.FreePlaces(5, 1)) == 0.0f);
	const std::optional<EX::Finish> done = s.BuildFinished(21);
	KT1_CHECK(done && done->carrier == 5 && !done->external);
	KT1_CHECK(s.FreeAfterBuilds(5, carry.FreePlaces(5, 1)) == 1.0f);
}

KT1_CASE("CARRIER-ARRIVALS", "incoming flights and unfinished aircraft reserve the same places") {
	CY::State carry;
	carry.defs.resize(2);
	carry.defs[1].storage = 3.0f;
	carry.stored[5] = {20};
	EX::State s;
	s.BuildStarted(21, 5, true);
	KT1_CHECK(carry.QueueArrival(5, 22, true, true));
	KT1_CHECK(s.FreeAfterBuilds(5, carry.UnreservedPlaces(5, 1)) == 0.0f);   // no place for another finished aircraft: it stays outside
	KT1_CHECK(s.FreeAfterBuilds(5, carry.FreePlaces(5, 1)) == 1.0f);         // 22 can still land
	carry.CancelArrival(22);
	KT1_CHECK(s.FreeAfterBuilds(5, carry.UnreservedPlaces(5, 1)) == 1.0f);
	s.UnitGone(21);
	KT1_CHECK(s.FreeAfterBuilds(5, carry.UnreservedPlaces(5, 1)) == 2.0f);
}

KT1_CASE("MOBILE-FACTORY-QUEUE", "only shifted products from a mobile factory bypass duplicate cancellation") {
	EX::State s;
	s.defs.resize(3);
	s.defs[1].builder = true;
	KT1_CHECK(s.QueueProduct(1, true, true));
	KT1_CHECK(!s.QueueProduct(2, true, true));    // ordinary engineer
	KT1_CHECK(!s.QueueProduct(1, true, false));   // fixed construction site
	KT1_CHECK(!s.QueueProduct(1, false, true));   // replacement order
	KT1_CHECK(!s.QueueProduct(-1, true, true));
}

KT1_CASE("MOBILE-FACTORY-INSIDE", "a mobile factory makes its own product inside it, from its start to its end, and nobody else's") {
	EX::State s;
	s.BuildStarted(21, 5, true);
	s.BuildStarted(22, 5, false);
	KT1_CHECK(s.MakesInside(21, 5) && s.MakesInside(22, 5));
	KT1_CHECK(!s.MakesInside(22, 6) && !s.MakesInside(23, 5));   // another builder's help, another site
	s.BuildFinished(22);
	s.UnitGone(5);
	KT1_CHECK(!s.MakesInside(22, 5) && !s.MakesInside(21, 5));
}

KT1_CASE("MOBILE-FACTORY-NEXT", "a done product is let go wherever it stands, and the next starts when it is out: 2 s from a bay, 2.1 s from a deck") {
	using EX::NextProductStep;
	using EX::ProductStep;
	KT1_CHECK(NextProductStep(true, true, true, false) == ProductStep::Make);
	KT1_CHECK(NextProductStep(true, true, false, true) == ProductStep::LetGo);     // done and still held: out of reach while the factory drives on
	KT1_CHECK(NextProductStep(true, false, false, false) == ProductStep::LetGo);   // lost, or let go already
	KT1_CHECK(NextProductStep(false, false, false, true) == ProductStep::Wait);
	KT1_CHECK(NextProductStep(false, false, false, false) == ProductStep::Start);
	EX::State s;
	s.LetsOut(5, 100, EX::LET_OUT_BAY, 30);
	s.LetsOut(6, 100, EX::LET_OUT_DECK, 30);
	KT1_CHECK(s.LettingOut(5, 159) && !s.LettingOut(5, 160));
	KT1_CHECK(s.LettingOut(6, 162) && !s.LettingOut(6, 163));
	KT1_CHECK(!s.LettingOut(7, 100));
	s.UnitGone(5);
	KT1_CHECK(!s.LettingOut(5, 101));   // a recycled id waits for nothing
}

KT1_CASE("MOBILE-FACTORY-HOME", "finished units gather 5 map units south of where their factory was finished (CAiBuilderImpl.cpp:359-397), not where it is now; anew for a new owner (SimUtils.lua:386)") {
	EX::State s;
	s.defs.resize(3);
	s.defs[1].builder = true;
	s.SetHome(5, 1, {800.0f, 1600.0f}, 8.0f);
	s.SetHome(6, 2, {800.0f, 1600.0f}, 8.0f);   // no mobile factory
	KT1_CHECK(!s.Home(6) && !s.Home(7));
	KT1_CHECK(s.Home(5) && s.Home(5)->x == 800.0f && s.Home(5)->z == 1640.0f);
	s.BuildStarted(21, 5, false);
	s.BuildFinished(21);
	KT1_CHECK(s.Home(5) && s.Home(5)->z == 1640.0f);   // its products change nothing
	s.UnitGone(5);
	KT1_CHECK(!s.Home(5));                             // a recycled id has none
	s.SetHome(5, 1, {80.0f, 160.0f}, 8.0f);
	KT1_CHECK(s.Home(5) && s.Home(5)->x == 80.0f && s.Home(5)->z == 200.0f);
}

KT1_CASE("MOBILE-FACTORY-POINT", "the rally counts from where the attached factory hangs (defaultcomponents.lua:887-902), turned with its maker; once the player's orders are gone, anew from there along the maker's facing (CAiBuilderImpl.cpp:419-445)") {
	// facing south (+z), 4 map units behind the middle: 4 to the north; facing east: 4 to the west
	const EX::Spot south = EX::FactorySpot(800.0f, 1600.0f, 0.0f, 1.0f, -4.0f, 8.0f), east = EX::FactorySpot(800.0f, 1600.0f, 1.0f, 0.0f, -4.0f, 8.0f);
	KT1_CHECK(south.x == 800.0f && south.z == 1568.0f);
	KT1_CHECK(east.x == 768.0f && east.z == 1600.0f);
	for (const char* code : {"T4-LAND-MEGA-A", "T4-NAV-MEGA-A", "T4-NAV-MEGA-Y", "T3-NAV-CARR-X", "T3-NAV-CARR-Y", "T3-NAV-CARR-Z"}) KT1_CHECK(EX::FactoryAhead(code) < 0.0f);
	KT1_CHECK(EX::FactoryAhead("T1-LAND-TANK-A") == 0.0f);
	EX::State s;
	s.defs.resize(3);
	s.defs[1].builder = true;
	s.SetHome(5, 1, east, 8.0f);
	KT1_CHECK(s.Home(5) && s.Home(5)->x == 768.0f && s.Home(5)->z == 1640.0f);     // along the map's z whatever way it faces
	s.RallyEmptied(5, 1, east, 1.0f, 0.0f, 8.0f);
	KT1_CHECK(s.Home(5) && s.Home(5)->x == 808.0f && s.Home(5)->z == 1600.0f);     // along its own facing
	s.RallyEmptied(6, 2, east, 1.0f, 0.0f, 8.0f);
	KT1_CHECK(!s.Home(6));                                                         // no mobile factory
}

KT1_CASE("MOBILE-FACTORY-LEFT-OUT", "an aircraft that stays outside its carrier goes to the rally point as a rolled-off unit does; only a stored one has no orders (defaultcomponents.lua:959-977)") {
	KT1_CHECK(EX::SentToRally(true, false));
	KT1_CHECK(EX::SentToRally(false, false));
	KT1_CHECK(!EX::SentToRally(false, true));
}

KT1_CASE("MOBILE-FACTORY-CANCEL", "stop clears deferred orders and a lost or given factory cannot pull old builds to its successor") {
	EX::State s;
	s.held[5] = {1, 0, {}};
	s.retry[5] = {-1, 0, {}};   // save made before builds waited in the native queue
	s.BuildStarted(21, 5, true);
	s.BuildStarted(22, 5, false);
	s.BuildStarted(23, 6, true);
	s.CancelOrders(5);
	KT1_CHECK(s.held.empty() && s.retry.empty());
	KT1_CHECK(s.FreeAfterBuilds(5, 1.0f) == 0.0f);   // an unfinished aircraft still exists
	s.held[5] = {1, 0, {}};
	s.held[6] = {1, 0, {}};
	s.UnitGone(5);
	KT1_CHECK(s.held.count(5) == 0 && s.held.count(6) == 1);
	KT1_CHECK(!s.BuildFinished(21) && !s.BuildFinished(22));
	KT1_CHECK(s.FreeAfterBuilds(5, 1.0f) == 1.0f);
	KT1_CHECK(s.FreeAfterBuilds(6, 1.0f) == 0.0f && s.underBy.at(23) == 6);
}

KT1_CASE("CARRIER-EXTERNAL", "a no-storage carrier's naval build is never stored or ridden: it rolls off beside the carrier") {
	CY::State carry;
	carry.defs.resize(2);   // def 1, the battleship, has no spc_carry_storage_slots
	EX::State s;
	s.defs.resize(3);
	s.defs[1].builder = true;
	s.defs[2].flies = false;
	s.BuildStarted(20, 5, false);
	KT1_CHECK(s.external.count(20) == 1 && s.external.at(20) == 5);
	KT1_CHECK(s.underBy.count(20) == 0);                  // it never rides the hull
	KT1_CHECK(s.building.count(5) == 0);                  // and takes no aircraft slot
	KT1_CHECK(carry.FreePlaces(5, 1) == 0.0f && carry.StoredCount(5) == 0);
	const std::optional<EX::Finish> done = s.BuildFinished(20);
	KT1_CHECK(done && done->carrier == 5 && done->external);
	KT1_CHECK(s.external.empty() && s.underBy.empty() && carry.StoredCount(5) == 0);
}

KT1_CASE("CARRIER-LAUNCH", "0.2 s at 30 steps/s, as the original: the front aircraft launches every 6 steps until the deck is empty") {
	KT1_CHECK(CY::Def{}.launchInterval == 0.2f);
	CY::State s;
	s.defs.resize(2);
	KT1_CHECK(s.Of(1).launchInterval == 0.2f);
	s.stored[5] = {10, 11, 12};
	s.carrierOf = {{10, 5}, {11, 5}, {12, 5}};
	s.launching[5] = {};
	std::vector<int32_t> launched, at;
	for (int32_t f = 0; f <= 40; ++f) {
		const int32_t a = s.LaunchFront(5, f, s.Of(1).launchInterval, 30);
		if (a >= 0) {
			launched.push_back(a);
			at.push_back(f);
		}
	}
	KT1_CHECK(launched == std::vector<int32_t>({10, 11, 12}));
	KT1_CHECK(at == std::vector<int32_t>({0, 6, 12}));
	KT1_CHECK(s.stored.count(5) == 0 && s.launching.count(5) == 0 && s.carrierOf.empty());
}
