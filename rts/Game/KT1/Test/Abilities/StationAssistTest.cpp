/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Abilities core cases (SPC-008 v2): an engineering station's assist pick, by hand from the original's guard scan.

#include <vector>

#include "Game/KT1/Core/Abilities/AbilitiesState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Abilities;

Fact Made(int32_t id, float distSq, bool ally = true, bool moving = false,
	bool building = false, bool damaged = false, bool reclaimable = false, float radius = 0.0f) {
	Fact f;
	f.id = id; f.distSq = distSq; f.radius = radius; f.ally = ally; f.moving = moving;
	f.building = building; f.damaged = damaged; f.reclaimable = reclaimable;
	return f;
}
}

KT1_CASE("ABILITIES-STATION-YARD", "a station classified as a factory still assists through its drones (SPC-008 R2)") {
	Def station;
	KT1_CHECK(!station.StationCanAssist(false, true));   // plain factory
	station.reach = 64;
	KT1_CHECK(!station.StationCanAssist(false, true));   // no station drones
	station.drones = 2;
	KT1_CHECK(station.StationCanAssist(false, true));    // engine cleared canAssist on the factory
	KT1_CHECK(!station.StationCanAssist(false, false));  // explicit restriction on a non-factory
	KT1_CHECK(station.StationCanAssist(true, false));
	const float dx = 960.4f - 900.0f;
	const auto site = PickAssist({Made(2, dx * dx, true, false, true)}, *station.reach, station.exact);
	KT1_CHECK(site && site->kind == AssistKind::Build && site->id == 2);
	KT1_CHECK(!station.WorksItself());                    // the drones build, whether alive or lost: the tower adds nothing
}

KT1_CASE("ABILITIES-DS144-OWN-ARMS", "a station with no drones assists at its whole rate and has no drone switch (DS-000144)") {
	Def station;
	station.reach = 120;
	KT1_CHECK(station.StationCanAssist(true, false));
	KT1_CHECK(station.WorksItself());
	KT1_CHECK(!station.DroneSwitch());
	station.drones = 2;
	KT1_CHECK(station.DroneSwitch());
}

KT1_CASE("ABILITIES-STATION-NEAREST", "the nearest build or repair in reach wins, a nearer reclaim ignored (SPC-008 R2)") {
	const std::vector<Fact> facts = {
		Made(1, 100.0f, true, false, true),
		Made(2, 25.0f, true, false, false, true),
		Made(3, 1.0f, true, false, false, false, true),
	};
	const std::optional<AssistPick> pick = PickAssist(facts, 10.0f, true);
	KT1_CHECK(pick && pick->kind == AssistKind::Repair && pick->id == 2);
	const std::vector<Fact> build = {
		Made(4, 4.0f, true, false, true),
		Made(5, 9.0f, true, false, false, true),
	};
	const std::optional<AssistPick> b = PickAssist(build, 10.0f, true);
	KT1_CHECK(b && b->kind == AssistKind::Build && b->id == 4);
}

KT1_CASE("ABILITIES-STATION-RECLAIM", "only with no build or repair in reach, and the reach is exact or takes the radius (SPC-008 R2)") {
	const std::vector<Fact> only = {Made(7, 81.0f, true, false, false, false, true, 1.0f)};
	const std::optional<AssistPick> r = PickAssist(only, 9.0f, false);
	KT1_CHECK(r && r->kind == AssistKind::Reclaim && r->id == 7);
	KT1_CHECK(PickAssist(only, 9.0f, true));    // on the exact boundary it is in
	KT1_CHECK(!PickAssist(only, 8.0f, true));   // 9 elmos away: exact reach 8 leaves it out
	KT1_CHECK(PickAssist(only, 8.0f, false));   // reach plus its 1 elmo radius takes it in
	const std::vector<Fact> mixed = {
		Made(8, 81.0f, true, false, false, false, true, 1.0f),
		Made(9, 100.0f, true, false, false, true),
	};
	const std::optional<AssistPick> m = PickAssist(mixed, 10.0f, false);
	KT1_CHECK(m && m->kind == AssistKind::Repair && m->id == 9);
}

KT1_CASE("ABILITIES-STATION-SKIP", "an enemy or moving candidate is never picked, even when nearest (SPC-008 R2)") {
	const std::vector<Fact> facts = {
		Made(1, 1.0f, false, false, false, true),
		Made(3, 3.0f, true, true, false, true),
		Made(4, 100.0f, true, false, false, true),
	};
	const std::optional<AssistPick> pick = PickAssist(facts, 10.0f, false);
	KT1_CHECK(pick && pick->kind == AssistKind::Repair && pick->id == 4);
	KT1_CHECK(!PickAssist({Made(5, 1.0f, false, false, false, true)}, 10.0f, false));
}

// Was: an aircraft is never picked. faf-re CUnitPodAssist.cpp:117-155 (the nearby scan) asks for no layer, only that it stands still.
KT1_CASE("ABILITIES-STATION-HELPS", "a still aircraft is helped, and a whole unit that upgrades or loads a missile, the nearest first (faf-re CUnitPodAssist.cpp:117-177)") {
	Fact helped = Made(1, 4.0f);
	KT1_CHECK(!PickAssist({helped}, 10.0f, false));   // whole and idle
	helped.helped = true;
	const auto one = PickAssist({helped, Made(2, 9.0f, true, false, false, true)}, 10.0f, false);
	KT1_CHECK(one && one->kind == AssistKind::Repair && one->id == 1);
	helped.moving = true;
	const auto two = PickAssist({helped, Made(2, 9.0f, true, false, false, true)}, 10.0f, false);
	KT1_CHECK(two && two->id == 2);
}
