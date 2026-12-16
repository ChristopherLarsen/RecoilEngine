/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core, engine-free: tech progression. Codes, tiers and ids are the tests' own.

#include "Game/KT1/Core/EconomyRules/Tech.h"
#include "Game/KT1/Test/KT1Test.h"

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
	d[LAND1] = {"t1_fac_land_a", {}, {}, false, 1};
	d[LAND2] = {"x2", {}, {}, true, 2};                       // a factory by its flag: land, primary
	d[SECOND2] = {"t2_sfac_land_a", {}, {}, false, 2};
	d[AIR1] = {"t1_fac_air_a", {}, {}, false, 1};
	d[SEA1] = {"t1_fac_nav_a", {}, {}, false, 1};
	d[TANK] = {"t1_land_tank_a", {}, {}, false, 3};
	d[NAMED] = {"custom", std::string("secondary"), std::string("space"), false, 2};
	d[ROLE_ONLY] = {"custom2", std::string("secondary"), {}, false, 1};   // no domain at all
	d[ODD] = {"t1_fac_land_b", std::string("tertiary"), {}, false, 1};
	d[EVEN_NAMED] = {"custom3", std::string("primary"), std::string("space"), false, 2};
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

KT1_CASE("ECOR-TECH-FROZEN", "a secondary is frozen while its army's best primary of the domain is below its tier") {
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

KT1_CASE("ECOR-TECH-START", "only a matching primary releases work and its loss keeps the support queue") {
	auto defs = Defs();
	const int station = static_cast<int>(defs.size());
	defs.push_back({"T2-ENGSTN-A", {}, {}, true, 2});
	defs.push_back({"t3_engstn_a", {}, {}, true, 3});
	defs.push_back({"T3-GATE-X", {}, {}, true, 3});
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
