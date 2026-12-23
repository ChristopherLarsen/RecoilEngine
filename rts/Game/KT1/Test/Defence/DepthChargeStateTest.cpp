/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Defence core cases (07-001): a depth charge projectile lures enemy torpedoes onto itself. Its hits: InterceptorStateTest.cpp.

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Defence/DefenceSave.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Defence;

class World final : public DefenceWorld {
public:
	std::map<int32_t, std::vector<float>> units, missiles;
	std::map<int32_t, int32_t> ally;
	std::vector<int32_t> shots, kills, killUnits;
	std::vector<std::pair<int32_t, int32_t>> lures;
	std::vector<int32_t> aims, lost;
	bool UnitPosition(int32_t u, float (&p)[3]) override { auto& v = units[u]; p[0] = v[0]; p[1] = v[1]; p[2] = v[2]; return true; }
	int32_t AllyTeam(int32_t u) override { return ally[u]; }
	bool Inactive(int32_t) override { return false; }
	bool MissilePosition(int32_t m, float (&p)[3]) override {
		auto it = missiles.find(m);
		if (it == missiles.end()) return false;
		p[0] = it->second[0]; p[1] = it->second[1]; p[2] = it->second[2];
		return true;
	}
	int32_t PeriodOverride(int32_t) override { return NONE; }
	void Shot(int32_t, int32_t, int32_t m) override { shots.push_back(m); }
	void Kill(int32_t u, int32_t, int32_t m) override { kills.push_back(m); killUnits.push_back(u); }
	void Lure(int32_t, int32_t) override {}   // the flare's, for rockets
	void LureTorpedo(int32_t m, int32_t c) override { lures.emplace_back(m, c); }
	void LureAim(int32_t m, const float (&)[3]) override { aims.push_back(m); }
	void LureLost(int32_t m) override { lost.push_back(m); }
	float Random() override { return 0; }
};

DefenceState Make() {
	DefenceState s;
	s.weapons.resize(3);
	s.defends.assign(3, false);
	s.flareWeapons.resize(3);
	s.isFlare.assign(3, false);
	s.chargeWeapons.resize(3);
	s.isCharge.assign(3, false);
	s.chargeWeapons[2] = ChargeWeapon{9.5f, 3};
	s.isCharge[2] = true;
	return s;
}

StepValues Values() { return StepValues{0.5f, 0, 20}; }
} // namespace

KT1_CASE("DEPTHCHARGE-LURE", "an enemy torpedo inside the charge's radius is lured once, with no delayed kill; a friendly torpedo, an enemy rocket and one outside are untouched") {
	DefenceState s = Make();
	World w;
	s.ChargeCreated(100, 0, 5, 2);
	s.ChargeCreated(101, 0, 6, 2);
	w.missiles[100] = {0, 0, 0};
	w.missiles[101] = {0, 0, 0};
	s.MissileCreated(40, 1, 1, MissileKind::Torpedo);
	s.MissileCreated(41, 0, 1, MissileKind::Torpedo);   // friendly
	s.MissileCreated(42, 1, 1, MissileKind::Rocket);    // rockets are not lured by a charge
	s.MissileCreated(43, 1, 1, MissileKind::Torpedo);   // outside the radius
	w.missiles[40] = {9, 0, 0};
	w.missiles[41] = {9, 0, 0};
	w.missiles[42] = {5, 0, 0};
	w.missiles[43] = {0, 0, 10};
	Step(s, 100, Values(), w);
	KT1_CHECK(w.lures.size() == 1 && w.lures[0].first == 40 && w.lures[0].second == 100);
	KT1_CHECK(s.missiles[0].redirected && !s.missiles[1].redirected && !s.missiles[2].redirected && !s.missiles[3].redirected);
	KT1_CHECK_EQ(s.missiles[0].killAt, NONE);
	KT1_CHECK_EQ(s.charges[0].deflected, 1);
	KT1_CHECK_EQ(s.charges[1].deflected, 0);
	KT1_CHECK(w.kills.empty());
	Step(s, 101, Values(), w);   // a second charge does not re-lure it
	KT1_CHECK_EQ(w.lures.size(), static_cast<size_t>(1));
	KT1_CHECK_EQ(s.charges[0].deflected, 1);
}

KT1_CASE("DEPTHCHARGE-CAP-CONTACT", "a charge lures three torpedoes and no fourth; a torpedo it was not launched at passes through it") {
	DefenceState s = Make();
	World w;
	s.ChargeCreated(100, 0, 5, 2);
	w.missiles[100] = {0, 0, 0};
	s.MissileCreated(40, 1, 1, MissileKind::Torpedo);
	s.MissileCreated(41, 1, 1, MissileKind::Torpedo);
	s.MissileCreated(42, 1, 1, MissileKind::Torpedo);
	s.MissileCreated(43, 1, 1, MissileKind::Torpedo);
	w.missiles[40] = {9, 0, 0};
	w.missiles[41] = {0, 9, 0};
	w.missiles[42] = {0, 0, 9};
	w.missiles[43] = {5, 5, 5};
	Step(s, 100, Values(), w);
	KT1_CHECK(w.lures.size() == 3 && w.lures[0].first == 40 && w.lures[1].first == 41 && w.lures[2].first == 42);
	KT1_CHECK_EQ(s.charges[0].deflected, 3);
	KT1_CHECK(!s.missiles[3].redirected && s.missiles[3].killAt == NONE);
	w.missiles[43] = {1, 0, 0};
	Step(s, 101, Values(), w);
	KT1_CHECK(w.kills.empty());
	KT1_CHECK_EQ(w.lures.size(), static_cast<size_t>(3));
	KT1_CHECK_EQ(s.missiles.size(), static_cast<size_t>(4));
	KT1_CHECK_EQ(s.charges[0].deflected, 3);
}

KT1_CASE("DEPTHCHARGE-LURE-LOST", "a lured torpedo is steered at its charge every step; once the charge is gone it is let go once, and another charge may lure it") {
	DefenceState s = Make();
	World w;
	s.ChargeCreated(100, 0, 5, 2);
	w.missiles[100] = {0, 0, 0};
	s.MissileCreated(40, 1, 1, MissileKind::Torpedo);
	w.missiles[40] = {9, 0, 0};
	Step(s, 100, Values(), w);
	w.missiles[40] = {30, 0, 0};   // out of the sphere again: still lured
	Step(s, 101, Values(), w);
	KT1_CHECK(w.aims == std::vector<int32_t>({40, 40}));
	KT1_CHECK_EQ(s.missiles[0].lure, 100);
	s.ChargeGone(100);
	KT1_CHECK_EQ(s.missiles[0].lure, LURE_LOST);
	Step(s, 102, Values(), w);
	KT1_CHECK(w.lost == std::vector<int32_t>({40}) && w.aims.size() == 2);
	KT1_CHECK(s.missiles[0].lure == NONE && !s.missiles[0].redirected && w.kills.empty());
	Step(s, 103, Values(), w);
	KT1_CHECK_EQ(w.lost.size(), static_cast<size_t>(1));
	s.ChargeCreated(100, 0, 5, 2);   // the id given to a new charge
	w.missiles[100] = {30, 0, 5};
	Step(s, 104, Values(), w);
	KT1_CHECK(w.lures.size() == 2 && s.missiles[0].lure == 100);
}

KT1_CASE("DEPTHCHARGE-SAVE", "the charge, its deflected count and the torpedo's redirect survive a save byte-identically (v7); a charge of a def that does not charge and a cut chunk are refused") {
	KT1_CHECK_EQ(SAVE_VERSION, 7u);
	DefenceState s = Make();
	World w;
	s.ChargeCreated(100, 0, 5, 2);
	w.missiles[100] = {0, 0, 0};
	s.MissileCreated(40, 1, 1, MissileKind::Torpedo);
	w.missiles[40] = {9, 0, 0};
	Step(s, 100, Values(), w);
	KT1_CHECK(s.missiles[0].redirected && s.missiles[0].killAt == NONE);
	KT1::Core::Registry::Writer wr;
	SaveDefence(s, wr);
	const std::string bytes = wr.Bytes();
	DefenceState o = Make();
	KT1::Core::Registry::Reader r(bytes);
	KT1_CHECK(LoadDefence(o, r) && r.Ok() && r.AtEnd());
	KT1_CHECK(o.charges.size() == 1 && o.charges[0].projectile == 100 && o.charges[0].ally == 0 && o.charges[0].launcher == 5 && o.charges[0].weaponDef == 2 && o.charges[0].deflected == 1);
	KT1_CHECK(o.missiles.size() == 1 && o.missiles[0].redirected && o.missiles[0].killAt == NONE && o.missiles[0].lure == 100);
	KT1::Core::Registry::Writer again;
	SaveDefence(o, again);
	KT1_CHECK(again.Bytes() == bytes);
	Step(o, 101, Values(), w);   // the restored redirect still stops a second lure
	KT1_CHECK_EQ(w.lures.size(), static_cast<size_t>(1));
	KT1_CHECK_EQ(o.charges[0].deflected, 1);
	DefenceState noCharge = Make();
	noCharge.isCharge[2] = false;
	KT1::Core::Registry::Reader rn(bytes);
	KT1_CHECK(!LoadDefence(noCharge, rn));
	for (size_t cut = 0; cut < bytes.size(); ++cut) {
		const std::string part = bytes.substr(0, cut);
		KT1::Core::Registry::Reader rc(part);
		DefenceState x = Make();
		KT1_CHECK(!(LoadDefence(x, rc) && rc.Ok() && rc.AtEnd()));
	}
}
