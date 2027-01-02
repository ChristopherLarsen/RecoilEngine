/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core, engine-free: tech progression. Codes, tiers and ids are the tests' own.

#include "Game/KT1/Core/EconomyRules/Tech.h"
#include "Game/KT1/Test/KT1Test.h"
#include "Game/KT1/Test/TestIdent.h"

using KT1::Test::Is;
using KT1::Test::Race;

namespace {

using namespace KT1::Core::EconomyRules::Tech;

KT1_CASE("ECOR-TECH-QUEUE", "upgrading a plant defers production without discarding the order") {
	for (const bool freeBuild : {false, true}) {
		const auto waiting = Start(false, freeBuild, true);
		KT1_CHECK(!waiting.allow && !waiting.drop);
		KT1_CHECK(Start(false, freeBuild, false).allow);
	}
	KT1_CHECK(!Start(true, false, false).allow);
}

enum Def { LAND1, LAND2, SECOND2, AIR1, SEA1, TANK, NAMED, ROLE_ONLY, ODD, EVEN_NAMED };

std::vector<DefInput> Defs() {
	std::vector<DefInput> d(10);
	d[LAND1] = {Is("T1-BLD-FAC-LAND"), {}, {}, false, 1};
	d[LAND2] = {{}, {}, {}, true, 2};                       // a factory by its flag: land, primary
	d[SECOND2] = {Is("T2-BLD-ANNEX-LAND"), {}, {}, false, 2};
	d[AIR1] = {Is("T1-BLD-FAC-AIR"), {}, {}, false, 1};
	d[SEA1] = {Is("T1-BLD-FAC-NAV"), {}, {}, false, 1};
	d[TANK] = {Is("T1-LAND-TANK"), {}, {}, false, 3};
	d[NAMED] = {{}, std::string("secondary"), std::string("space"), false, 2};
	d[ROLE_ONLY] = {{}, std::string("secondary"), {}, false, 1};   // no domain at all
	d[ODD] = {Is("T1-BLD-FAC-LAND"), std::string("tertiary"), {}, false, 1};
	d[EVEN_NAMED] = {{}, std::string("primary"), std::string("space"), false, 2};
	return d;
}

} // namespace

KT1_CASE("ECOR-TECH-ROLES", "roles and domains from the code, the factory flag and the unit's own words") {
	Tech t;
	t.Reset(Defs());
	KT1_CHECK(t.Def(LAND1)->role == Role::Primary && t.Def(LAND1)->domain == t.Domain("land"));
	KT1_CHECK(t.Def(LAND2)->role == Role::Primary && t.Def(LAND2)->domain == t.Domain("land"));
	KT1_CHECK(t.Def(SECOND2)->role == Role::Secondary);
	KT1_CHECK(t.Def(AIR1)->domain == t.Domain("air") && t.Def(SEA1)->domain == t.Domain("sea"));
	KT1_CHECK(t.Def(TANK)->role == Role::None && t.Def(TANK)->domain == NO_DOMAIN);
	KT1_CHECK(t.Def(NAMED)->role == Role::Secondary && t.Def(NAMED)->domain == t.Domain("space"));
	KT1_CHECK(t.Def(ODD)->role == Role::None && t.Def(ODD)->domain == t.Domain("land"));
	KT1_CHECK(t.Domain("nowhere") == NO_DOMAIN && t.Def(99) == nullptr && t.Def(-1) == nullptr);
}

KT1_CASE("ECOR-TECH-FROZEN", "no secondary may be placed or converted to while its army's best primary of the domain is below its tier") {
	Tech t;
	t.Reset(Defs());
	const int land = t.Domain("land");
	KT1_CHECK(t.Frozen(SECOND2, 0));
	t.Add(1, LAND1, 0);
	KT1_CHECK(t.Frozen(SECOND2, 0) && t.Best(0, land) == 1);
	t.Add(2, LAND2, 0);
	KT1_CHECK(!t.Frozen(SECOND2, 0) && t.Best(0, land) == 2);
	KT1_CHECK(t.Frozen(SECOND2, 1));               // another army
	t.Add(3, AIR1, 1);
	KT1_CHECK(t.Frozen(SECOND2, 1));               // another domain
	t.Drop(2, LAND2, 0);
	KT1_CHECK(t.Frozen(SECOND2, 0) && t.Best(0, land) == 1);
	t.Drop(2, LAND2, 0);                           // twice, and one never added: nothing
	t.Drop(7, TANK, 0);
	t.Add(4, TANK, 0);
	t.Add(5, SECOND2, 0);                          // a secondary is no primary
	KT1_CHECK(t.Best(0, land) == 1 && !t.Frozen(TANK, 0) && !t.Frozen(LAND2, 0) && !t.Frozen(ODD, 0));
	KT1_CHECK(t.Tier(SECOND2) == 2);
}

KT1_CASE("ECOR-TECH-START", "placing a secondary waits for a matching primary and keeps the order") {
	auto defs = Defs();
	const int station = static_cast<int>(defs.size());
	defs.push_back({Is("T2-BLD-ENGSTN"), {}, {}, true, 2});
	defs.push_back({Is("T3-BLD-ENGSTN"), {}, {}, true, 3});
	defs.push_back({Is("T3-BLD-GATE", Race::Arachnid), {}, {}, true, 3});
	Tech t;
	t.Reset(defs);
	for (int id = station; id < static_cast<int>(defs.size()); ++id) t.Add(id, id, 0);
	const auto start = [&](int team) { return Start(t.Frozen(SECOND2, team), false); };
	KT1_CHECK(t.Best(0, t.Domain("land")) == 0 && !start(0).allow && !start(0).drop);
	KT1_CHECK(Start(t.Frozen(SECOND2, 0), true).allow);   // fixed build time override
	t.Add(2, LAND2, 0);
	KT1_CHECK(start(0).allow);
	// The primary changes armies while the pad is blocked. Recheck before creating the unit.
	t.Drop(2, LAND2, 0);
	t.Add(2, LAND2, 1);
	KT1_CHECK(!start(0).allow && !start(0).drop && start(1).allow);
	t.Add(3, LAND2, 0);
	KT1_CHECK(start(0).allow);
}

KT1_CASE("ECOR-TECH-BUILDS", "BP2c: what a secondary builds with the primaries left") {
	// PARITY: lua.nx2 lua/sim/Unit.lua:447-474; faf-re ai/IAiCommandDispatchImpl.cpp:1031-1054 a barred entry leaves the queue
	enum { HQ2, HQ3, AIRHQ2, AIRHQ3, OTHERAIR3, SUP2, SUP3, T1, T2, T3, ENG2, ENG3, SITE, EXP, COUNT };
	std::vector<DefInput> d(COUNT);
	d[HQ2] = {Is("T2-BLD-FAC-LAND"), {}, std::string("land-A"), true, 2};
	d[HQ3] = {Is("T3-BLD-FAC-LAND"), {}, std::string("land-A"), true, 3};
	d[AIRHQ2] = {Is("T2-BLD-FAC-AIR"), {}, std::string("air-A"), true, 2};
	d[AIRHQ3] = {Is("T3-BLD-FAC-AIR"), {}, std::string("air-A"), true, 3};
	d[OTHERAIR3] = {Is("T3-BLD-FAC-AIR", Race::Arachnid), {}, std::string("air-X"), true, 3};
	d[SUP2] = {Is("T2-BLD-ANNEX-LAND"), {}, std::string("land-A"), true, 2};
	d[SUP3] = {Is("T3-BLD-ANNEX-LAND"), {}, std::string("land-A"), true, 3};
	d[T1] = {Is("T1-LAND-TANK"), {}, {}, false, 1, true};
	d[T2] = {Is("T2-LAND-TANK"), {}, {}, false, 2, true};
	d[T3] = {Is("T3-LAND-ASSAULT"), {}, {}, false, 3, true};
	d[ENG2] = {Is("T2-LAND-ENG"), {}, {}, false, 2, true};
	d[ENG3] = {Is("T3-LAND-ENG"), {}, {}, false, 3, true};
	d[SITE] = {Is("T2-BLD-PD"), {}, {}, false, 2, false};
	d[EXP] = {Is("T4-LAND-GIANT"), {}, {}, false, 4, true};
	const auto builds = [&](int factory, std::vector<int> primaries) {
		Tech t;
		t.Reset(d);
		for (size_t i = 0; i < primaries.size(); ++i) t.Add(static_cast<int>(i) + 1, primaries[i], 0);
		std::string out;
		for (const int product : {T1, T2, T3, ENG2, ENG3}) out += t.MayBuild(factory, product, 0) ? '1' : '0';
		KT1_CHECK(t.MayBuild(factory, SITE, 0) && t.MayBuild(factory, EXP, 0) && t.MayBuild(HQ2, T3, 0));
		return out;
	};
	KT1_CHECK(builds(SUP2, {}) == "10000");               // :455
	KT1_CHECK(builds(SUP2, {OTHERAIR3}) == "10000");      // another faction's
	KT1_CHECK(builds(SUP2, {AIRHQ2}) == "10010");         // :471-472
	KT1_CHECK(builds(SUP2, {AIRHQ3}) == "10011");         // :462-463
	KT1_CHECK(builds(SUP2, {HQ2}) == "11010");            // :467-468
	KT1_CHECK(builds(SUP3, {HQ2}) == "11010");
	KT1_CHECK(builds(SUP3, {HQ2, AIRHQ3}) == "11011");
	KT1_CHECK(builds(SUP3, {HQ3}) == "11111");            // :458-459
	const Creation barred = Start(false, false, false, true);
	KT1_CHECK(!barred.allow && barred.drop);
	KT1_CHECK(Start(false, true, false, true).allow);
	KT1_CHECK(!Start(false, false, true, true).drop);     // the plant upgrades: the queue waits
}

KT1_CASE("ECOR-TECH-NODOMAIN", "a secondary with no domain stays frozen, as the Lua (C-ECO-R2)") {
	Tech t;
	t.Reset(Defs());
	t.Add(1, LAND1, 0);
	t.Add(2, EVEN_NAMED, 0);
	KT1_CHECK(t.Frozen(ROLE_ONLY, 0));
	KT1_CHECK(!t.Frozen(NAMED, 0));
	t.Reset(Defs());
	KT1_CHECK(t.Frozen(NAMED, 0) && t.Best(0, t.Domain("land")) == 0);
}
