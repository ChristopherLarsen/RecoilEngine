/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/UnitCap, engine-free (LUA-FREE S27 M3): the cases of game-build tools/test/cases/mch_cap.lua that the Core decides.

#include "../KT1Test.h"

#include "Game/KT1/Core/UnitCap/UnitCapCore.h"

using namespace KT1::Core::UnitCap;

namespace {
	struct Fake {
		std::map<int32_t, int32_t> live;            // the exact counts the engine would give
		std::vector<int32_t> ally = {0, 1};
		World w;
		Fake() {
			w.allyTeams = [this](int32_t) { return ally; };
			w.recount = [this](int32_t t) { return live[t]; };
		}
	};
}

KT1_CASE("UCAP-CORE-REFUSE", "a producer at the cap is refused and flagged once; below it again it is restored, then cleared") {
	Fake f;
	Cap c;
	c.gaia = 9;
	c.Start({0, 1, 9}, true, 2);
	c.Created(10, 5, 0); c.Created(11, 5, 0);
	f.live[0] = 2;
	auto a = c.AllowCreation(f.w, 5, 100, 0, false, 0, 0, 0, 0, 30);
	KT1_CHECK(!a.allow && a.flagWait);
	a = c.AllowCreation(f.w, 5, 100, 0, false, 0, 0, 0, 0, 31);
	KT1_CHECK(!a.allow && !a.flagWait && c.waiting.at(100).n == 2 && c.waiting.at(100).since == 30);
	c.Destroyed(10);
	f.live[0] = 1;
	int restored = 0;
	auto out = c.Restores(f.w, 40, [](int32_t) { return true; }, [](int32_t) { return 0; },
		[&](int32_t p, const Wait& wt) { restored += (p == 100 && wt.def == 5); });
	KT1_CHECK(restored == 1 && out.size() == 1 && c.waiting.at(100).restored);
	a = c.AllowCreation(f.w, 5, 100, 0, false, 0, 0, 0, 0, 41);
	KT1_CHECK(a.allow && a.clearWait && c.waiting.count(100) == 0);
}

KT1_CASE("UCAP-CORE-EXEMPT", "exempt kinds and gaia are never counted or refused; no cap is never at cap") {
	Fake f;
	Cap c;
	c.gaia = 9;
	c.exempt.insert(7);
	c.Start({0, 9}, true, 1);
	c.Created(1, 7, 0); c.Created(2, 5, 9);
	KT1_CHECK(c.Count(f.w, 0) == 0 && c.counted.empty());
	KT1_CHECK(c.AllowCreation(f.w, 7, 3, 0, false, 0, 0, 0, 0, 0).allow);
	Cap none;
	none.Start({0}, false, 0);
	KT1_CHECK(!none.AtCap(f.w, 0) && none.AllowSpawn(f.w, 5, 0) && std::isinf(none.CapOf(f.w, 0)));
}

KT1_CASE("UCAP-CORE-COMMON", "common control: one cap at the allyteam's first team, the count summed over it") {
	Fake f;
	Cap c;
	c.commonMode = true;
	c.Start({0, 1}, true, 3);
	c.Created(1, 5, 0); c.Created(2, 5, 1);
	KT1_CHECK(c.Count(f.w, 1) == 2 && c.CapOf(f.w, 1) == 3.0f);
	c.SetCap(f.w, 1, 10);
	KT1_CHECK(c.cap.at(0) == 10.0f);
	c.Given(2, 5, 0);
	KT1_CHECK(c.count.at(1) == 0 && c.count.at(0) == 2);
}

KT1_CASE("UCAP-CORE-TRANSFER", "transfers and captures over the cap are refused; the game's own handovers pass") {
	Fake f;
	f.live[1] = 1;
	Cap c;
	c.Start({0, 1}, true, 1);
	c.Created(1, 5, 1);
	KT1_CHECK(!c.AllowTransfer(f.w, 5, 1) && !c.AllowCapture(f.w, 1, 5) && c.AllowCapture(f.w, 1, -1));
	KT1_CHECK(!c.AllowSpawn(f.w, 5, 1));
	c.bypass = true;
	KT1_CHECK(c.AllowTransfer(f.w, 5, 1) && c.AllowSpawn(f.w, 5, 1));
	c.bypass = false; c.strict = false;
	KT1_CHECK(c.AllowSpawn(f.w, 5, 1));
}

KT1_CASE("UCAP-CORE-SHARE", "L.CapShare: none, allies only, all; the cap floored over the takers") {
	const std::vector<Remaining> r = {{1, true}, {2, false}, {3, true}};
	KT1_CHECK(CapShare("none", 100, r).empty());
	auto a = CapShare("allies", 101, r);
	KT1_CHECK(a.size() == 2 && a.at(1) == 50.0f && a.at(3) == 50.0f);
	a = CapShare("all", 100, r);
	KT1_CHECK(a.size() == 3 && a.at(2) == 33.0f);
	KT1_CHECK(CapShare("allies", 100, {{2, false}}).empty());
}

KT1_CASE("UCAP-CORE-SCORE", "mch_score Tally: losses always, destroyed only by an enemy, command units count kills") {
	auto t = Tally(100, 50, true, 0, true, 1, true, 0.5f);
	KT1_CHECK(t.size() == 5 && t[0].value == 50.0f && t[2].team == 1 && t[4].value == 1.0f);
	KT1_CHECK(Tally(100, 0, false, 0, true, 1, false, 1).size() == 1);   // an ally: losses only; zero energy not written
	KT1_CHECK(Tally(100, 50, false, 0, true, 0, true, 1).size() == 2);   // own team
}
