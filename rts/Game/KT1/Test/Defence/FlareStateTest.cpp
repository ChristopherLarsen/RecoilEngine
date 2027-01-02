/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Defence core cases (07-002): a flare projectile lures enemy tactical rockets onto itself.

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
	bool UnitPosition(int32_t u, float (&p)[3]) override { auto& v = units[u]; p[0] = v[0]; p[1] = v[1]; p[2] = v[2]; return true; }
	int32_t AllyTeam(int32_t u) override { return ally[u]; }
	bool allied = false;   // ally teams 0 and 1
	bool SameSide(int32_t a, int32_t b) override { return a == b || (allied && a + b == 1); }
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
	void Lure(int32_t m, int32_t f) override { lures.emplace_back(m, f); }
	float Random() override { return 0; }
	std::vector<std::pair<int32_t, float>> aims;   // (missile, x it is steered at)
	void LureAim(int32_t m, const float (&p)[3]) override { aims.emplace_back(m, p[0]); }
};

DefenceState Make() {
	DefenceState s;
	s.weapons.resize(3);
	s.defends.assign(3, false);
	s.flareWeapons.resize(3);
	s.isFlare.assign(3, false);
	s.flareWeapons[2] = FlareWeapon{{13.5f, 18.5f, 23.5f}, 205};
	s.isFlare[2] = true;
	return s;
}

// 20 steps a second: the delayed kill is floor(1.05 * 20 + 0.5) = 21 steps after the lure (Random() is 0)
StepValues Values() { return StepValues{0.5f, 0, 20}; }
} // namespace

KT1_CASE("FLARE-LURE", "an enemy rocket inside the outer sphere is lured once, with its delayed kill set; a friendly, a torpedo and one outside are untouched") {
	DefenceState s = Make();
	World w;
	s.FlareCreated(100, 0, 5, 2);
	s.FlareCreated(101, 0, 6, 2);
	w.missiles[100] = {0, 0, 0};
	w.missiles[101] = {0, 0, 0};
	s.MissileCreated(40, 1, 1, MissileKind::Rocket);
	s.MissileCreated(41, 0, 1, MissileKind::Rocket);    // friendly
	s.MissileCreated(42, 1, 1, MissileKind::Torpedo);   // torpedoes are not lured
	s.MissileCreated(43, 1, 1, MissileKind::Rocket);    // outside the outer sphere
	w.missiles[40] = {20, 0, 0};
	w.missiles[41] = {20, 0, 0};
	w.missiles[42] = {10, 0, 0};
	w.missiles[43] = {0, 0, 24};
	Step(s, 100, Values(), w);
	KT1_CHECK(w.lures.size() == 1 && w.lures[0].first == 40 && w.lures[0].second == 100);
	KT1_CHECK(s.missiles[0].redirected && !s.missiles[1].redirected && !s.missiles[2].redirected && !s.missiles[3].redirected);
	KT1_CHECK_EQ(s.missiles[0].killAt, 121);
	KT1_CHECK_EQ(s.missiles[0].launcher, 5);
	KT1_CHECK_EQ(s.flares[0].redirected, 1);
	KT1_CHECK_EQ(s.flares[1].redirected, 0);
	KT1_CHECK(w.kills.empty());
	Step(s, 101, Values(), w);   // a second flare does not re-lure it
	KT1_CHECK_EQ(w.lures.size(), static_cast<size_t>(1));
}

KT1_CASE("FLARE-ALLIED", "teams not locked: a rocket of an allied ally team with another number is left alone") {
	for (const bool allied : {true, false}) {
		DefenceState s = Make();
		World w;
		w.allied = allied;
		s.FlareCreated(100, 0, 5, 2);
		w.missiles[100] = {0, 0, 0};
		s.MissileCreated(40, 1, 1, MissileKind::Rocket);
		w.missiles[40] = {20, 0, 0};
		Step(s, 100, Values(), w);
		KT1_CHECK(w.lures.empty() == allied);
	}
}

KT1_CASE("FLARE-CAP-CONTACT", "a flare lures three rockets and no fourth; any rocket touching the body dies at once by the launcher, cap or not") {
	DefenceState s = Make();
	World w;
	s.FlareCreated(100, 0, 5, 2);
	w.missiles[100] = {0, 0, 0};
	s.MissileCreated(40, 1, 1, MissileKind::Rocket);
	s.MissileCreated(41, 1, 1, MissileKind::Rocket);
	s.MissileCreated(42, 1, 1, MissileKind::Rocket);
	s.MissileCreated(43, 1, 1, MissileKind::Rocket);
	w.missiles[40] = {20, 0, 0};
	w.missiles[41] = {0, 20, 0};
	w.missiles[42] = {0, 0, 20};
	w.missiles[43] = {12, 16, 0};   // also 20 away, in 3D
	Step(s, 100, Values(), w);
	KT1_CHECK(w.lures.size() == 3 && w.lures[0].first == 40 && w.lures[1].first == 41 && w.lures[2].first == 42);
	KT1_CHECK_EQ(s.flares[0].redirected, 3);
	KT1_CHECK(!s.missiles[3].redirected && s.missiles[3].killAt == NONE);
	w.missiles[43] = {1, 0, 0};   // inside the 8.4 contact radius
	Step(s, 101, Values(), w);
	KT1_CHECK(w.kills.size() == 1 && w.kills[0] == 43 && w.killUnits[0] == 5);
	KT1_CHECK_EQ(w.lures.size(), static_cast<size_t>(3));
	KT1_CHECK_EQ(s.missiles.size(), static_cast<size_t>(3));
	KT1_CHECK_EQ(s.flares[0].redirected, 3);
}

KT1_CASE("FLARE-KILL-SAVE", "a lured rocket is killed at its killAt by the flare's launcher; the flare, its count and the kill step survive a save") {
	DefenceState s = Make();
	World w;
	s.FlareCreated(100, 0, 5, 2);
	w.missiles[100] = {0, 0, 0};
	s.MissileCreated(40, 1, 1, MissileKind::Rocket);
	w.missiles[40] = {20, 0, 0};
	Step(s, 100, Values(), w);
	KT1_CHECK_EQ(s.missiles[0].killAt, 121);
	KT1::Core::Registry::Writer wr;
	SaveDefence(s, wr);
	const std::string bytes = wr.Bytes();
	DefenceState o = Make();
	KT1::Core::Registry::Reader r(bytes);
	KT1_CHECK(LoadDefence(o, r) && r.Ok() && r.AtEnd());
	KT1_CHECK(o.flares.size() == 1 && o.flares[0].projectile == 100 && o.flares[0].weaponDef == 2 && o.flares[0].redirected == 1);
	KT1_CHECK(o.missiles.size() == 1 && o.missiles[0].redirected && o.missiles[0].killAt == 121 && o.missiles[0].launcher == 5);
	KT1::Core::Registry::Writer again;
	SaveDefence(o, again);
	KT1_CHECK(again.Bytes() == bytes);
	Step(o, 120, Values(), w);
	KT1_CHECK(w.kills.empty() && o.missiles.size() == 1);
	Step(o, 121, Values(), w);
	KT1_CHECK(w.kills.size() == 1 && w.kills[0] == 40 && w.killUnits[0] == 5 && o.missiles.empty());
	for (size_t cut = 0; cut < bytes.size(); ++cut) {
		const std::string part = bytes.substr(0, cut);
		KT1::Core::Registry::Reader rc(part);
		DefenceState x = Make();
		KT1_CHECK(!(LoadDefence(x, rc) && rc.Ok() && rc.AtEnd()));
	}
}

KT1_CASE("FLARE-STEERS", "a lured rocket is steered at the flare every step, wherever the flare has got to; with the flare gone it flies on to its kill") {
	DefenceState s = Make();
	World w;
	s.FlareCreated(100, 0, 5, 2);
	w.missiles[100] = {0, 0, 0};
	s.MissileCreated(40, 1, 1, MissileKind::Rocket);
	s.MissileCreated(41, 1, 1, MissileKind::Rocket);   // out of the sphere
	w.missiles[40] = {20, 0, 0};
	w.missiles[41] = {200, 0, 0};
	Step(s, 100, Values(), w);
	w.missiles[100][0] = 3;
	Step(s, 101, Values(), w);
	KT1_CHECK(w.aims == (std::vector<std::pair<int32_t, float>>{{40, 0.0f}, {40, 3.0f}}));
	KT1_CHECK(w.lures.size() == 1 && s.missiles[0].lure == 100);
	s.FlareGone(100);
	KT1_CHECK(s.missiles[0].lure == NONE && s.missiles[0].redirected);
	Step(s, 102, Values(), w);
	KT1_CHECK_EQ(w.aims.size(), static_cast<size_t>(2));
	Step(s, 121, Values(), w);
	KT1_CHECK(w.kills == std::vector<int32_t>({40}) && s.missiles.size() == 1);
}
