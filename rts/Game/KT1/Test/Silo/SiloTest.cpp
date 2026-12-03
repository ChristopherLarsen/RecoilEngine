/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Silo core cases (LUA-FREE S14): spc_silo.lua's sums, by hand from the Lua.

#include <string>

#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Core/Silo/SiloState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Silo;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::WalkIn;
using KT1::Core::Registry::WalkOut;
using KT1::Core::Registry::Writer;
}

KT1_CASE("SILO-BANDS", "CMB-010 v6 R10: a zone without spread is one area hit; a spread one a ring per step, inner first in a step") {
	Def d;
	d.inner = {2.0f, 10.0f, 1, 0.0f};
	d.outer = {8.0f, 5.0f, 4, 2.0f};
	const std::vector<Band> b = Bands(d, 100, 10);
	KT1_CHECK(b.size() == 5);
	KT1_CHECK(b[0].inner && b[0].area && b[0].hi == 2.0f && b[0].at == 100);
	KT1_CHECK(!b[1].inner && b[1].area && b[1].lo == -1.0f && b[1].hi == 2.0f);
	KT1_CHECK(!b[2].area && b[2].at == 105 && b[2].lo == 2.0f && b[2].hi == 4.0f);
	KT1_CHECK(b[4].at == 115 && b[4].hi == 8.0f);
}

KT1_CASE("SILO-FLIGHT", "a missile's place is the straight line; an interceptor's time is its run-up and then its top speed") {
	Missile m;
	m.kind = 1;
	m.launchFrame = 10; m.hitFrame = 20;
	m.x = 100;
	float x, z;
	PositionAt(m, 15, x, z);
	KT1_CHECK(x == 50.0f && z == 0.0f);
	PositionAt(m, 5, x, z);
	KT1_CHECK(x == 0.0f);
	KT1_CHECK(ReachFrames(16, 0, 0, 2, 8, 10) == 10.0f);
	KT1_CHECK(Hittable(m, 13, 3) && !Hittable(m, 12, 3));
	m.redirected = true;
	KT1_CHECK(!Hittable(m, 13, 3));
}

KT1_CASE("SILO-PURGE", "an ended missile stays while an interceptor of the step before names it") {
	State s;
	s.all[1].dead = 2; s.all[1].deadFrame = 5;
	s.allIcpt[4].target = 1; s.allIcpt[4].result = 1; s.allIcpt[4].lastFrame = 5;
	s.Purge(5);
	KT1_CHECK(s.all.size() == 1 && s.allIcpt.size() == 1);
	s.Purge(6);
	KT1_CHECK(s.all.empty() && s.allIcpt.empty());
}

KT1_CASE("SILO-SAVE", "a save that reads back to the same bytes; a cut one is refused") {
	State s;
	s.defs.resize(3);
	s.defs[1].buildTime = 4.0f;
	s.silos[5].store = 2;
	s.all[1].aim = Aim{7, 0.5f, -0.5f};
	s.all[1].engageable[5] = 12;
	s.missiles = {1};
	s.waves.push_back({1, 2, 3, 1, 5, 0, {Band{9, true, false, 1, 2}}});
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
	const std::string half = w.Bytes().substr(0, w.Bytes().size() / 2);
	Reader cut(half);
	State u;
	WalkIn broken(cut);
	broken(u);
	KT1_CHECK(!broken.Ok());
}
