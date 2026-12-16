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
KT1_CASE("ECOFRAME-RECIPIENT", "destroyed recipients decline outstanding grants even after their unit ID is reused") {
	EF::State s;
	const auto first = s.Keep({EF::CHARGE, 7, 1, 15});
	const auto second = s.Keep({EF::CHARGE, 7, 1, 5});
	const auto aid = s.Keep({EF::SHIELD, 7, 0, 4});
	const auto other = s.Keep({EF::CHARGE, 6, 1, 2});
	s.Forget(7);
	const auto replacement = s.Keep({EF::CHARGE, 7, 1, 3});
	KT1_CHECK(s.Pending(EF::CHARGE, 7, 1) == 3 && s.Pending(EF::SHIELD, 7) == 0);
	EF::Ask got;
	KT1_CHECK(!s.Take(first, got) && !s.Take(second, got) && !s.Take(aid, got));
	KT1_CHECK(s.Take(other, got) && got.unit == 6 && s.Take(replacement, got) && got.amount == 3);
}

KT1_CASE("ECOFRAME-PENDING", "unsettled work counts only for the same target, kind and upgrade serial") {
	EF::State s;
	const auto tag = s.Keep({EF::UPGRADE, 7, 3, 0.25f});
	s.Keep({EF::UPGRADE, 7, 3, 0.125f});
	s.Keep({EF::UPGRADE, 7, 4, 0.5f});
	s.Keep({EF::UPGRADE, 6, 3, 0.5f});
	s.Keep({EF::SHIELD, 7, 0, 2});
	s.Keep({EF::SHIELD, 7, 0, 4});
	KT1_CHECK(s.Pending(EF::SHIELD, 7) == 6);
	KT1_CHECK(s.Pending(EF::UPGRADE, 7, 3) == 0.375f);
	EF::Ask got;
	KT1_CHECK(s.Take(tag, got) && s.Pending(EF::UPGRADE, 7, 3) == 0.125f);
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
