/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core cases of the rules MatchStats, MatchFreeze and Touches: by hand from the Lua.
#include "Game/KT1/Core/MatchFreeze/FreezeState.h"
#include "Game/KT1/Core/MatchStats/StatsState.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Core/Touches/TouchesState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace MS = KT1::Core::MatchStats;
namespace MF = KT1::Core::MatchFreeze;
namespace TO = KT1::Core::Touches;
namespace Registry = KT1::Core::Registry;

namespace {
template<class S> bool Back(S& s, S& t) {
	Registry::Writer w;
	Registry::WalkOut a(w);
	a(s);
	Registry::Reader r(w.Bytes());
	Registry::WalkIn b(r);
	b(t);
	return b.Ok();
}
}

KT1_CASE("SMALL-CLASS", "the first class that fits: commander, super, air, structure, naval, land") {
	MS::DefFacts f;
	KT1_CHECK(MS::ClassOf(f) == MS::Structure);
	f.speed = 1;
	KT1_CHECK(MS::ClassOf(f) == MS::Land);
	f.minWaterDepth = 1;
	KT1_CHECK(MS::ClassOf(f) == MS::Naval);
	f.canFly = true;
	KT1_CHECK(MS::ClassOf(f) == MS::Air);
	f.tier = MS::SUPER_TIER;
	KT1_CHECK(MS::ClassOf(f) == MS::Super);
	f.commandUnit = true;
	KT1_CHECK(MS::ClassOf(f) == MS::Commander);
}
KT1_CASE("SMALL-COUNT", "each army, kind and class counts by itself") {
	MS::State s;
	s.Bump(1, MS::Built, MS::Air);
	KT1_CHECK(s.Bump(1, MS::Built, MS::Air) == 2 && s.Bump(0, MS::Built, MS::Air) == 1 && s.Bump(1, MS::Kills, MS::Land) == 1);
}
KT1_CASE("SMALL-HOLD", "a release hold ends at its step, in unit order") {
	TO::State s;
	s.holds = {{5, 30}, {2, 30}, {3, 31}};
	KT1_CHECK(s.Due(29).empty() && s.Due(30) == std::vector<int32_t>({2, 5}));
}
KT1_CASE("SMALL-SAVE", "the saved states come back") {
	MS::State a, a2;
	a.Bump(1, MS::Lost, MS::Naval);
	a.commandDeaths = 3;
	MF::State b, b2;
	b.at = 900;
	b.stores[1] = {10, 20};
	TO::State c, c2;
	c.felled[7] = true;
	c.holds[4] = 18;
	KT1_CHECK(Back(a, a2) && a2.commandDeaths == 3 && a2.counts == a.counts);
	KT1_CHECK(Back(b, b2) && b2.Frozen() && b2.stores[1].energy == 20);
	KT1_CHECK(Back(c, c2) && c2.felled.count(7) == 1 && c2.holds[4] == 18);
}
