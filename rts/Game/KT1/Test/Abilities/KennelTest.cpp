/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Abilities core cases (SPC-016): the Kennel's drone kind, who does its work, and the save.

#include "Game/KT1/Core/Abilities/AbilitiesState.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Abilities;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::WalkIn;
using KT1::Core::Registry::WalkOut;
using KT1::Core::Registry::Writer;
}

KT1_CASE("V19-POD-DOCK", "a pod with no job docks on a standing host too, and leads a walking one by 10 original ticks (CUnitPodAssist.cpp:348-352)") {
	using KT1::Core::Abilities::PodDockAim;
	auto a = PodDockAim(false, 200, 100, 100, 100, 0, 0, 3, 8);
	KT1_CHECK(!a.carried && a.x == 100 && a.z == 100);          // standing: it flies to the host
	a = PodDockAim(false, 104, 100, 100, 100, 0, 0, 3, 8);
	KT1_CHECK(a.carried && a.x == 100);
	a = PodDockAim(false, 200, 100, 100, 100, 0.5f, -0.25f, 3, 8);
	KT1_CHECK(!a.carried && a.x == 115 && a.z == 92.5f);        // walking: 30 of our steps ahead
	a = PodDockAim(false, 115, 93, 100, 100, 0.5f, -0.25f, 3, 8);
	KT1_CHECK(a.carried && a.x == 100 && a.z == 100);
	a = PodDockAim(true, 200, 100, 100, 100, 0.5f, 0, 3, 8);
	KT1_CHECK(a.carried && a.x == 100);                         // once on, it rides; a job clears that
}

KT1_CASE("ABILITIES-KENNEL-KIND", "a station's drone kind: its configured one wins, else the drone def's work and costs (SPC-016)") {
	const std::optional<Kind> derived = StationKind(std::nullopt, Kind{520, 105, 1050});
	KT1_CHECK(derived.has_value());
	if (derived) KT1_CHECK(derived->work == 520.0f && derived->mass == 105.0f && derived->energy == 1050.0f);
	const std::optional<Kind> configured = StationKind(Kind{1, 2, 3}, Kind{520, 105, 1050});
	KT1_CHECK(configured.has_value());
	if (configured) KT1_CHECK(configured->work == 1.0f && configured->mass == 2.0f && configured->energy == 3.0f);
	KT1_CHECK(!StationKind(std::nullopt, std::nullopt).has_value());
}

KT1_CASE("ABILITIES-KENNEL-SCALE", "a station with drones does no work itself, one without works at its whole rate (SPC-008 v3 R2)") {
	Def station;
	KT1_CHECK(station.WorksItself());
	for (const int32_t drones : {1, 2, 4}) {
		station.drones = drones;
		KT1_CHECK(!station.WorksItself());
	}
}

KT1_CASE("ABILITIES-DRONE-DETACH", "a transferred or surviving drone leaves its owner, order and dock once") {
	State s;
	const Work task{8, 44.0f};
	auto& carrier = s.carriers[0];
	carrier.drones = {4, 5};
	carrier.given[4] = task;
	carrier.docked = {4, 5};
	s.cmdDroneOwner = {{4, 0}, {5, 0}};
	const auto freed = s.DetachDrone(4);
	KT1_CHECK(freed && freed->carrier && freed->owner == 0 && freed->docked && freed->order == task);
	KT1_CHECK(!s.cmdDroneOwner.count(4) && s.cmdDroneOwner.count(5) && !s.DetachDrone(4));
	KT1_CHECK(carrier.given.empty() && carrier.docked.size() == 1 && carrier.docked.count(5));
	KT1_CHECK(carrier.drones.size() == 1 && carrier.drones.front() == 5);

	auto& station = s.stations[7];
	station.want = 2;
	station.drones = {10, 11};
	station.given[10] = task;
	s.droneOwner = {{10, 7}, {11, 7}};
	station.docked = {{10, 1}};
	const auto given = s.DetachDrone(10);
	KT1_CHECK(given && !given->carrier && given->owner == 7 && given->docked && given->order == task && station.docked.empty());
	KT1_CHECK(station.given.empty() && station.drones.size() == 1 && station.want == 2);
	KT1_CHECK(!s.droneOwner.count(10) && s.droneOwner.count(11));
	s.stations.at(7).given[11] = task;
	s.HandOver(7);
	const auto passing = s.DetachDrone(11);
	KT1_CHECK(passing && !passing->docked && passing->order == task && s.handing->drones.empty() && s.handing->given.empty() && s.droneOwner.empty());
}

KT1_CASE("ABILITIES-KENNEL-HANDOVER", "an upgraded station takes its drones with the work they were given (SPC-016 R5)") {
	State s;
	const Work job{40, 44.0f};
	s.stations[7].drones = {10, 11};
	s.stations[7].given[10] = job;
	s.stations[7].docked[11] = 2;
	s.droneOwner = {{10, 7}, {11, 7}};
	KT1_CHECK(!s.TakeOver(8) && s.stations.count(8) == 0);   // none are passing
	s.HandOver(7);
	KT1_CHECK(s.handing && s.stations.empty());
	KT1_CHECK(s.TakeOver(8) && !s.handing);
	const Station& now = s.stations.at(8);
	KT1_CHECK(now.drones == (std::vector<int32_t>{10, 11}) && now.given.size() == 1 && now.given.at(10) == job);
	KT1_CHECK(s.droneOwner.at(10) == 8 && s.droneOwner.at(11) == 8);
	KT1_CHECK(now.docked.size() == 1 && now.docked.at(11) == 2);   // V19: it stays in its dock
	// so its order still reads as the station's, and the switch or a pause can end it
	KT1_CHECK(PodQueue(&now.given.at(10), true, 1, job, false) == PodControl::Automatic);
}

KT1_CASE("ABILITIES-DRONE-GIVEN", "a drone helps an upgrade only while its own station has given it that unit (SPC-008 v3)") {
	State s;
	const Work mend{40, 7.0f};
	s.stations[7].drones = {10, 11};
	s.stations[7].given[10] = mend;        // its own station's upgrade
	s.droneOwner = {{10, 7}, {11, 7}};
	s.carriers[3].given[20] = {40, 3.0f};
	s.cmdDroneOwner = {{20, 3}};
	KT1_CHECK(s.Given(10, mend) && !s.Given(11, mend));
	KT1_CHECK(!s.Given(10, {40, 8.0f}) && !s.Given(10, {90, 7.0f}));
	KT1_CHECK(s.Given(20, {40, 3.0f}) && !s.Given(20, mend) && !s.Given(99, mend));
	s.stations[7].given.clear();           // withdrawn: the switch, a pause or a player's order
	KT1_CHECK(!s.Given(10, mend));
}

KT1_CASE("ABILITIES-DRONE-BERTH", "a station's drone is docked until there is work, launches for it at once and comes back (V19)") {
	// made docked; no work: it stays, also while a wait alone pauses it
	KT1_CHECK(!PodBusy(false, 0, false) && !PodBusy(false, 1, true));
	KT1_CHECK(BerthOf(true, false, true, true) == Berth::Keep && BerthOf(true, false, false, true) == Berth::Keep);
	// work its station gave, also with no order left (an upgrade it helps), or an order of its own: out
	KT1_CHECK(PodBusy(true, 0, false) && PodBusy(false, 1, false) && PodBusy(false, 2, true));
	KT1_CHECK(BerthOf(true, true, true, true) == Berth::Launch && BerthOf(false, true, false, false) == Berth::Keep);
	// done: home, and into the dock only once it is there
	KT1_CHECK(BerthOf(false, false, true, false) == Berth::Home && BerthOf(false, false, true, true) == Berth::Dock);
	KT1_CHECK(BerthOf(false, false, false, false) == Berth::Keep);   // paused out there: it stays
	// orders that send it off its dock before it takes them: move, repair, reclaim, guard and an insert; not stop or wait
	for (const int32_t cmd : {10, 40, 90, 25, 1}) KT1_CHECK(LeavesDock(cmd));
	KT1_CHECK(!LeavesDock(0) && !LeavesDock(5));
}

KT1_CASE("ABILITIES-DRONE-DOCKS", "each docked drone has its own dock, and a lost drone's dock is the next one's (V19)") {
	Station s;
	for (const int32_t drone : {10, 11, 12}) s.docked[drone] = s.FreeDock();
	KT1_CHECK(s.docked.at(10) == 1 && s.docked.at(11) == 2 && s.docked.at(12) == 3);
	s.docked.erase(11);
	KT1_CHECK_EQ(s.FreeDock(), 2);
}

KT1_CASE("ABILITIES-DRONE-PAID", "a blocked station or command drone retries delivery without a second rebuild") {
	std::optional<float> station = 0.5f;
	int attempts = 0;
	const auto blocked = [&] { ++attempts; return false; };
	KT1_CHECK(!DeliverDrone(station, *station, blocked));
	KT1_CHECK_EQ(attempts, 0);
	station = 1.0f;
	KT1_CHECK(DeliverDrone(station, *station, blocked));
	KT1_CHECK(station && *station == 1.0f);
	std::optional<Job> carrier{Job{}};
	carrier->progress = 1.0f;
	KT1_CHECK(DeliverDrone(carrier, carrier->progress, blocked));
	KT1_CHECK(carrier && carrier->progress == 1.0f);
	KT1_CHECK_EQ(attempts, 2);
	const auto open = [&] { ++attempts; return true; };
	KT1_CHECK(DeliverDrone(station, 1.0f, open));
	KT1_CHECK(DeliverDrone(carrier, 1.0f, open));
	KT1_CHECK(!station && !carrier);
	KT1_CHECK(!DeliverDrone(carrier, 1.0f, open));
	KT1_CHECK_EQ(attempts, 4);
}

KT1_CASE("ABILITIES-KENNEL-SAVE", "a Kennel's def kind and its station's want save and read back to the same bytes (SPC-016)") {
	State s;
	s.defs.resize(2);
	s.defs[1].drones = 2;
	s.defs[1].kind = Kind{520, 105, 1050};
	s.stations[4].want = 2;
	s.stations[4].job = 1.0f;
	Writer w;
	WalkOut a(w);
	a(s);
	Reader r(w.Bytes());
	State t;
	WalkIn in(r);
	in(t);
	KT1_CHECK(in.Ok() && r.AtEnd());
	Writer again;
	WalkOut b(again);
	b(t);
	KT1_CHECK(again.Bytes() == w.Bytes());
	KT1_CHECK(t.defs[1].drones == 2 && t.defs[1].kind.has_value());
	KT1_CHECK_EQ(t.defs[1].kind->work, 520.0f);
	KT1_CHECK_EQ(t.defs[1].kind->mass, 105.0f);
	KT1_CHECK_EQ(t.defs[1].kind->energy, 1050.0f);
	KT1_CHECK_EQ(t.stations.at(4).want, 2);
	KT1_CHECK(t.stations.at(4).job == 1.0f);
}
