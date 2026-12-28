/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: sampled fighter wings use the normal contrail budget and continuity tests.

#include "Game/KT1/Test/UnitFx/UnitFxTestRig.h"

using namespace UnitFxTest;

KT1_RATE_CASE("UFXW-CONTRAIL-WINGPAIR", "a banked pair replaces the hull trail and never bridges a socket or visibility gap") {
	const int hz = testCase.StepsPerSecond();
	Rig rig(testCase, hz);
	const Env e = rig.Ask();
	rig.config.trails.max_air = 1;
	std::vector<Seen> air{Seen(1, 100), Seen(2, 100)};
	for (Seen& u : air) {
		u.def.flags = Fx::UnitDefFlag::CanFly | Fx::UnitDefFlag::Contrail;
		u.def.speed = 120;
		u.sample.pos = u.view.pos = {100, 200, 50};
		u.sample.vel = {0, 0, 120.0f / hz};
	}
	Fx::ContrailSample pair;
	pair.count = 2;
	pair.point[0] = {104.5f, 200, 49};
	pair.point[1] = {95.5f, 200, 49};
	auto views = Views(air);
	const auto pulse = [&](int tenth) { EmitContrails(rig.s, rig.At(tenth * hz / 10), e, views); };
	pulse(1);   // hull fallback
	views[0].contrail = &pair;
	pulse(2);
	KT1_CHECK_EQ(rig.s.contrails.used, 0);
	KT1_CHECK_EQ(rig.s.tails.size(), 1u);
	air[0].sample.pos.z += 12;
	views[0].pos.z += 11;
	pair.point[0] = {103, 203, 61};
	pair.point[1] = {97, 197, 61};
	pulse(3);
	KT1_CHECK_EQ(rig.s.contrails.used, 2);
	const auto& left = rig.s.contrails.slots[0];
	const auto& right = rig.s.contrails.slots[1];
	KT1_CHECK(Near(left.p0t[0], 104.5f) && Near(left.p1t[1], 203) && Near(left.p1t[2], 60));
	KT1_CHECK(Near(right.p0t[0], 95.5f) && Near(right.p1t[1], 197) && Near(right.p1t[2], 60));
	views[1].icon = true;
	views[0].visible = false;
	pulse(4);
	views[0].visible = true;
	pulse(5);
	views[0].contrail = nullptr;
	pulse(6);
	KT1_CHECK_EQ(rig.s.contrails.used, 2);
	KT1_CHECK_EQ(rig.counters.exhaust, 0u);
}
