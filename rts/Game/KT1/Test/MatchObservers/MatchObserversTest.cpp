/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core test: observers and late join (REQ MCH-008; Core/MatchObservers).

#include "Game/KT1/Core/MatchObservers/Observers.h"
#include "Game/KT1/Test/KT1Test.h"

namespace MO = KT1::Core::MatchObservers;

KT1_CASE("OBSERVERS-DEFEAT", "R2: a defeated army's players become observers, in the order of their texts") {
	MO::State s;
	for (const int32_t p : {2, 10, 11}) s.roles[p] = MO::RoleOf(false, p == 11 ? 1 : 0);
	s.roles[4] = MO::RoleOf(true, 0);
	const std::vector<int32_t> changed = MO::OnDefeat(s, 0);
	KT1_CHECK(changed == std::vector<int32_t>({10, 2}));   // by the text of the ids
	KT1_CHECK(s.roles[2].observer && s.roles[2].view == "all" && s.roles[2].army == MO::NONE);
	KT1_CHECK(!s.roles[11].observer && s.roles[11].army == 1);
	KT1_CHECK(MO::OnDefeat(s, 0).empty());
}

KT1_CASE("OBSERVERS-DEFEAT-DISABLED", "disabling observation leaves no army control or unrestricted view") {
	MO::State s;
	s.roles[0] = MO::RoleOf(false, 2);
	KT1_CHECK(MO::OnDefeat(s, 2, false).empty());
	const auto& r = s.roles.at(0);
	KT1_CHECK(!r.observer && r.army == MO::NONE && r.view == "army(3)");
	KT1_CHECK(MO::MayAct(r, "camera", false) && !MO::MayAct(r, "order", false) && !MO::MayAct(r, "view", true));
}

KT1_CASE("OBSERVERS-ALLIED-SIGHT", "only permitted former players with no surviving human allies unlock full map") {
	KT1_CHECK(!MO::LockedView(MO::NONE, false, true));
	KT1_CHECK(MO::LockedView(0, true, true));
	KT1_CHECK(MO::LockedView(0, false, false));
	KT1_CHECK(!MO::LockedView(0, true, false));
}

KT1_CASE("OBSERVERS-JOIN", "R5: an observer joins a running match when allowed, a player never") {
	KT1_CHECK(MO::JoinRefusal(true, true) == nullptr);
	KT1_CHECK(std::string(MO::JoinRefusal(true, false)) == "observers are not allowed in this match");
	KT1_CHECK(std::string(MO::JoinRefusal(false, true)) == "players cannot join a running match");
}

KT1_CASE("OBSERVERS-RIGHTS", "R3, R4: what an observer may do and see") {
	MO::Role o = MO::RoleOf(true, 0), p = MO::RoleOf(false, 0);
	KT1_CHECK(MO::MayAct(p, "order", false) && !MO::MayAct(o, "order", false) && MO::MayAct(o, "camera", false));
	KT1_CHECK(!MO::MayAct(o, "chat_all", false) && MO::MayAct(o, "chat_all", true));
	KT1_CHECK(MO::SetView(o, "army(2)", 2) && o.view == "army(2)");
	KT1_CHECK(!MO::SetView(o, "army(3)", 2) && o.view == "army(2)");
	KT1_CHECK(!MO::SetView(o, "army(x)", 2) && !MO::SetView(o, "army()", 2) && !MO::SetView(o, "army(0)", 2));
	KT1_CHECK(MO::SetView(o, "all", 2) && o.view == "all");
}
