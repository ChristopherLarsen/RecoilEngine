/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// MOV-PAR M-2 (parity plan 3): a plain click with a group spreads it to formation slots, the front rank on the point.

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

#include "../KT1Test.h"
#include "Game/KT1/Core/Input/Formation.h"

using namespace KT1::Core::Input;

KT1_CASE("INPUT-MOVPAR-CLICK", "ten units clicked to a point: one formation order, distinct slots, the front rank on the point (MO3b), no speed matching") {
	std::vector<FormationUnit> units(10);
	for (int i = 0; i < 10; ++i) {
		units[i].member.id = i + 1;
		units[i].member.def = 1;
		units[i].member.role = F::Role::Front;
		units[i].member.footprint = 2;
		units[i].member.speed = 20.0f + static_cast<float>(i);
		units[i].member.x = 228.0f + 16.0f * static_cast<float>(i);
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
	float cx = 0.0f, front = -1e9f;
	std::set<std::pair<int, int>> seen;
	for (const auto& s: out.plan->slots) {
		cx += s.x;
		front = std::max(front, static_cast<float>(s.z));   // the group comes from the north
		seen.insert({static_cast<int>(std::lround(s.x)), static_cast<int>(std::lround(s.z))});
	}
	KT1_CHECK(std::abs(cx / 10.0f - 300.0f) <= 8.0f && std::abs(front - 200.0f) <= 8.0f);   // within 1 map unit
	KT1_CHECK(seen.size() == 10);                                            // no two units share a slot
}

KT1_CASE("INPUT-OR10-TIME", "OR10: a flick, however long, is a plain move; held 0.5 s it is a formation move, also with the mouse at rest") {
	std::vector<FormationUnit> units(6);
	for (int i = 0; i < 6; ++i) {
		units[i].member.id = i + 1;
		units[i].member.def = 1;
		units[i].member.role = F::Role::Front;
		units[i].member.footprint = 2;
		units[i].member.speed = 20.0f;
		units[i].member.x = 300.0f;
		units[i].member.z = -400.0f + static_cast<float>(i);
		units[i].mobile = true;
	}
	const auto stand = [](int, float, float) { return true; };
	Release flick;
	flick.press = {300, 5, 200};
	flick.order = 10;
	flick.release = Point{1100, 5, 200};    // 100 map units aside before the time is up
	const auto plain = Decide(flick, units, stand, {});
	KT1_CHECK(!plain.travel && plain.orders.size() == 1 && plain.orders[0].params[6] == 0.0f);
	KT1_CHECK(plain.orders[0].params[3] < 0.01f && plain.orders[0].params[4] > 0.99f);   // the way the group comes, not the mouse
	Release held = flick;
	held.release.reset();
	held.settled = true;
	const auto still = Decide(held, units, stand, {});
	KT1_CHECK(still.travel && still.orders[0].params[6] == 1.0f && still.orders[0].params[4] > 0.99f);
	held.release = flick.release;
	const auto turned = Decide(held, units, stand, {});
	KT1_CHECK(turned.travel && turned.orders[0].params[3] > 0.99f);                     // now the mouse sets the direction
	const auto one = Decide(held, {units[0]}, stand, {});
	KT1_CHECK(one.orders.size() == 1 && one.orders[0].cmd == 10 && !one.travel && !one.plan);   // one unit: always the plain order
}

#include "Game/KT1/Core/Formations/FormationHold.h"
#include "Game/KT1/Core/Formations/FormationState.h"

KT1_CASE("INPUT-DS95-CLICK-POINT", "DS-000095, MO3b: a click of more than one rank orders the clicked point, its front rank there and the next behind it, as a drag") {
	std::vector<FormationUnit> units(20);
	for (int i = 0; i < 20; ++i) {
		units[i].member.id = i + 1;
		units[i].member.def = 1;
		units[i].member.role = F::Role::Front;
		units[i].member.footprint = static_cast<F::Num>(1.1);
		units[i].member.speed = 20.0f;
		units[i].member.x = 148.0f + 16.0f * static_cast<float>(i);
		units[i].member.z = -400.0f;
		units[i].mobile = true;
	}
	FormationValues values;
	values.ranks = {{1, 10}};              // ten to a rank: two ranks
	Release d;
	d.press = {300, 5, 200};
	d.order = 10;
	const auto stand = [](int, float, float) { return true; };
	const auto click = Decide(d, units, stand, values);
	KT1_CHECK(click.orders.size() == 1 && click.plan && click.plan->slots.size() == 20);
	const std::vector<float>& p = click.orders[0].params;
	KT1_CHECK_EQ(p.size(), size_t(8));
	KT1_CHECK(p[0] == 300.0f && p[1] == 5.0f && p[2] == 200.0f);
	int inFront = 0;
	for (const auto& s: click.plan->slots) inFront += std::abs(static_cast<float>(s.z) - 200.0f) < 0.1f ? 1 : 0;
	KT1_CHECK(inFront == 10);                                                // PARITY:faf-re CAiFormationInstance.cpp:3059-3060
	const F::FormationParams read = F::Batch{0, false, p, {}}.Params();
	KT1_CHECK(read.x == 300 && read.z == 200 && !read.hasOrigin && read.LayX() == 300 && read.LayZ() == 200);

	d.release = Point{300, 5, 500};
	d.settled = true;                      // held for half a second
	const auto drag = Decide(d, units, stand, values);
	KT1_CHECK(drag.orders.size() == 1 && drag.orders[0].params.size() == 8);
	const F::FormationParams dragged = F::Batch{0, false, drag.orders[0].params, {}}.Params();
	KT1_CHECK(!dragged.hasOrigin && dragged.LayX() == 300 && dragged.LayZ() == 200);
}

KT1_CASE("FRM-MOVPAR-LAW", "MOV-PAR M-10: the continuous speed law: behind the reference faster, ahead slower, never above the own top speed") {
	namespace F = KT1::Core::Formations;
	const F::Num at = F::LawWant(5, 5, 10, 30, false);
	KT1_CHECK(at > 8.49 && at < 8.51);                     // the group speed, 0.85 x the slowest
	KT1_CHECK(F::LawWant(6, 5, 10, 30, false) > at);       // a map unit behind: faster
	KT1_CHECK(F::LawWant(4, 5, 10, 30, false) < at);       // ahead: slower
	KT1_CHECK(F::LawWant(4, 5, 10, 30, false) > 0.59 * at);   // 1 - 0.1 x 4
	KT1_CHECK(F::LawWant(50, 5, 10, 12, false) == 12);     // far behind: its own top speed
	KT1_CHECK(F::LawWant(6, 5, 10, 30, true) < F::LawWant(6, 5, 10, 30, false));   // aircraft: a gentler gain
}
