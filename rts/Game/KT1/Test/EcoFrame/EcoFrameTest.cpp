/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core cases of the rule EcoFrame: by hand from the Lua.
#include "Game/KT1/Core/EcoFrame/EcoFrameState.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Test/KT1Test.h"

namespace EF = KT1::Core::EcoFrame;
namespace Registry = KT1::Core::Registry;

KT1_CASE("ECOFRAME-ASK", "a request is answered once, under its own tag") {
	EF::State s;
	const int32_t a = s.Keep({EF::UPGRADE, 7, 3, 0.5f}), b = s.Keep({EF::CHARGE, 9, 2, 40});
	EF::Ask got;
	KT1_CHECK(a != b && s.Take(b, got) && got.kind == EF::CHARGE && got.unit == 9 && got.other == 2 && got.amount == 40);
	KT1_CHECK(!s.Take(b, got) && s.Take(a, got) && got.unit == 7 && s.asked.empty());
}
KT1_CASE("ECOFRAME-SETTLE", "ten settles a second, whole steps") {
	KT1_CHECK(EF::SettleSteps(30) == 3 && EF::SettleSteps(10) == 1 && EF::SettleSteps(1) == 1);
}
KT1_CASE("ECOFRAME-SAVE", "the state comes back") {
	EF::State s, t;
	s.Keep({EF::SHIELD, 4, 0, 12});
	s.noBlast = {2, 8};
	s.fixed[1] = 3;
	Registry::Writer w;
	Registry::WalkOut out(w);
	out(s);
	Registry::Reader r(w.Bytes());
	Registry::WalkIn in(r);
	in(t);
	EF::Ask got;
	KT1_CHECK(in.Ok() && t.lastTag == s.lastTag && t.Take(s.lastTag, got) && got.unit == 4 && got.amount == 12);
	KT1_CHECK(t.noBlast == s.noBlast && t.fixed == s.fixed && t.Free(1) && !t.Free(0));
}
