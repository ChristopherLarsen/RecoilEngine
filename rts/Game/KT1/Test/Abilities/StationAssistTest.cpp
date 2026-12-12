/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Abilities core cases (SPC-008 v2): an engineering station's assist pick, by hand from the original's guard scan.

#include <vector>

#include "Game/KT1/Core/Abilities/AbilitiesState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Abilities;

Fact Made(int32_t id, float distSq, bool ally = true, bool air = false, bool moving = false,
	bool building = false, bool damaged = false, bool reclaimable = false, float radius = 0.0f) {
	Fact f;
	f.id = id; f.distSq = distSq; f.radius = radius; f.ally = ally; f.air = air; f.moving = moving;
	f.building = building; f.damaged = damaged; f.reclaimable = reclaimable;
	return f;
}
}

KT1_CASE("ABILITIES-STATION-NEAREST", "the nearest build or repair in reach wins, a nearer reclaim ignored (SPC-008 R2)") {
	const std::vector<Fact> facts = {
		Made(1, 100.0f, true, false, false, true),
		Made(2, 25.0f, true, false, false, false, true),
		Made(3, 1.0f, true, false, false, false, false, true),
	};
	const std::optional<AssistPick> pick = PickAssist(facts, 10.0f, true);
	KT1_CHECK(pick && pick->kind == AssistKind::Repair && pick->id == 2);
	const std::vector<Fact> build = {
		Made(4, 4.0f, true, false, false, true),
		Made(5, 9.0f, true, false, false, false, true),
	};
	const std::optional<AssistPick> b = PickAssist(build, 10.0f, true);
	KT1_CHECK(b && b->kind == AssistKind::Build && b->id == 4);
}

KT1_CASE("ABILITIES-STATION-RECLAIM", "only with no build or repair in reach, and the reach is exact or takes the radius (SPC-008 R2)") {
	const std::vector<Fact> only = {Made(7, 81.0f, true, false, false, false, false, true, 1.0f)};
	const std::optional<AssistPick> r = PickAssist(only, 9.0f, false);
	KT1_CHECK(r && r->kind == AssistKind::Reclaim && r->id == 7);
	KT1_CHECK(PickAssist(only, 9.0f, true));    // on the exact boundary it is in
	KT1_CHECK(!PickAssist(only, 8.0f, true));   // 9 elmos away: exact reach 8 leaves it out
	KT1_CHECK(PickAssist(only, 8.0f, false));   // reach plus its 1 elmo radius takes it in
	const std::vector<Fact> mixed = {
		Made(8, 81.0f, true, false, false, false, false, true, 1.0f),
		Made(9, 100.0f, true, false, false, false, true),
	};
	const std::optional<AssistPick> m = PickAssist(mixed, 10.0f, false);
	KT1_CHECK(m && m->kind == AssistKind::Repair && m->id == 9);
}

KT1_CASE("ABILITIES-STATION-SKIP", "an enemy, air or moving candidate is never picked, even when nearest (SPC-008 R2)") {
	const std::vector<Fact> facts = {
		Made(1, 1.0f, false, false, false, false, true),
		Made(2, 2.0f, true, true, false, false, true),
		Made(3, 3.0f, true, false, true, false, true),
		Made(4, 100.0f, true, false, false, false, true),
	};
	const std::optional<AssistPick> pick = PickAssist(facts, 10.0f, false);
	KT1_CHECK(pick && pick->kind == AssistKind::Repair && pick->id == 4);
	const std::vector<Fact> none = {
		Made(5, 1.0f, false, false, false, false, true),
		Made(6, 2.0f, true, true, false, false, true),
	};
	KT1_CHECK(!PickAssist(none, 10.0f, false));
}
