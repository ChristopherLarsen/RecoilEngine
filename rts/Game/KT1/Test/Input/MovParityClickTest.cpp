/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// MOV-PAR M-2 (parity plan 3): a plain click with a group spreads it to formation slots round the point.

#include <cmath>
#include <set>
#include <utility>

#include "../KT1Test.h"
#include "Game/KT1/Core/Input/Formation.h"

using namespace KT1::Core::Input;

KT1_CASE("INPUT-MOVPAR-CLICK", "ten units clicked to a point: one formation order, distinct slots centred on the point, no speed matching") {
	std::vector<FormationUnit> units(10);
	for (int i = 0; i < 10; ++i) {
		units[i].member.id = i + 1;
		units[i].member.def = 1;
		units[i].member.role = F::Role::Front;
		units[i].member.footprint = 2;
		units[i].member.speed = 20.0f + static_cast<float>(i);
		units[i].member.x = 100.0f + 16.0f * static_cast<float>(i);
		units[i].member.z = -400.0f;
		units[i].mobile = true;
	}
	Release d;
	d.press = {300, 5, 200};
	d.order = 10;
	const auto out = Decide(d, units, [](int, float, float) { return true; }, {});
	KT1_CHECK(out.orders.size() == 1 && out.orders[0].cmd == CMD_FORMATION && out.orders[0].units.size() == 10);
	KT1_CHECK(out.plan && out.plan->slots.size() == 10 && !out.travel);
	KT1_CHECK(out.orders[0].params[6] == 0.0f);                              // no travel: no speed matching
	float cx = 0.0f, cz = 0.0f;
	std::set<std::pair<int, int>> seen;
	for (const auto& s: out.plan->slots) {
		cx += s.x;
		cz += s.z;
		seen.insert({static_cast<int>(std::lround(s.x)), static_cast<int>(std::lround(s.z))});
	}
	KT1_CHECK(std::abs(cx / 10.0f - 300.0f) <= 8.0f && std::abs(cz / 10.0f - 200.0f) <= 8.0f);   // within 1 map unit
	KT1_CHECK(seen.size() == 10);                                            // no two units share a slot
}

#include "Game/KT1/Core/Formations/FormationHold.h"

KT1_CASE("FRM-MOVPAR-LAW", "MOV-PAR M-10: the continuous speed law: behind the reference faster, ahead slower, never above the own top speed") {
	namespace F = KT1::Core::Formations;
	const F::Num at = F::LawWant(5, 5, 10, 30, false);
	KT1_CHECK(at > 8.3 && at < 8.5);                       // the group speed, 0.84 x the slowest
	KT1_CHECK(F::LawWant(6, 5, 10, 30, false) > at);       // a map unit behind: faster
	KT1_CHECK(F::LawWant(4, 5, 10, 30, false) < at);       // ahead: slower
	KT1_CHECK(F::LawWant(4, 5, 10, 30, false) >= 0.45 * at);   // at least 45 hundredths
	KT1_CHECK(F::LawWant(50, 5, 10, 12, false) == 12);     // far behind: its own top speed
	KT1_CHECK(F::LawWant(6, 5, 10, 30, true) < F::LawWant(6, 5, 10, 30, false));   // aircraft: a gentler gain
}
