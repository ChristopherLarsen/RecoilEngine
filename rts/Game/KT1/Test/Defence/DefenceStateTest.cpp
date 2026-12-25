/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Defence core cases (LUA-FREE S22): cmb_defence.lua's rules.

#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/Defence/DefenceSave.h"
#include "Game/KT1/Core/Defence/HoldFire.h"
#include "Game/KT1/Core/Defence/MissileClass.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Defence;

class World final : public DefenceWorld {
public:
	std::map<int32_t, std::vector<float>> units, missiles;
	std::map<int32_t, int32_t> ally;
	std::vector<int32_t> shots, kills;
	bool UnitPosition(int32_t u, float (&p)[3]) override { auto& v = units[u]; p[0] = v[0]; p[1] = v[1]; p[2] = v[2]; return true; }
	int32_t AllyTeam(int32_t u) override { return ally[u]; }
	bool inactive = false;
	bool Inactive(int32_t) override { return inactive; }
	bool MissilePosition(int32_t m, float (&p)[3]) override {
		auto it = missiles.find(m);
		if (it == missiles.end()) return false;
		p[0] = it->second[0]; p[1] = it->second[1]; p[2] = it->second[2];
		return true;
	}
	int32_t PeriodOverride(int32_t) override { return NONE; }
	void Shot(int32_t, int32_t, int32_t m) override { shots.push_back(m); }
	void Kill(int32_t, int32_t, int32_t m) override { kills.push_back(m); }
	std::vector<std::vector<int32_t>> fired;   // { unit, weapon, weapon def, shots, missile, kills before it }
	void Fired(int32_t u, int32_t n, int32_t d, int32_t k, int32_t m) override { fired.push_back({u, n, d, k, m, static_cast<int32_t>(kills.size())}); }
	void Lure(int32_t, int32_t) override {}
	float Random() override { return 0; }
};

DefenceState Make() {
	DefenceState s;
	s.weapons.resize(3);
	s.defends.assign(3, false);
	s.weapons[1] = DefenceWeapon{300, 30, 1, false, MissileKind::Rocket};
	s.defends[1] = true;
	s.weapons[2] = DefenceWeapon{300, 60, 1, true, MissileKind::Rocket};
	s.defends[2] = true;
	return s;
}
} // namespace

KT1_CASE("DEF-INACTIVE", "temporary disable preserves the cooldown and resumes on reactivation") {
	DefenceState s = Make();
	World w;
	w.units[5] = {0, 0, 0};
	w.ally[5] = 0;
	s.weapons[1].roster = true;
	s.DefenderCreated(5, {{1, 1}});
	s.MissileCreated(40, 1, 1, MissileKind::Rocket);
	w.missiles[40] = {100, 0, 0};
	w.inactive = true;
	Step(s, 10, StepValues{0.5f, 0}, w);
	KT1_CHECK(w.shots.empty() && w.kills.empty() && s.RosterReady(5) == 0);
	w.inactive = false;
	Step(s, 11, StepValues{0.5f, 0}, w);
	KT1_CHECK(w.shots.size() == 1 && s.RosterReady(5) == 41);
}

KT1_CASE("DEF-NEAREST", "CMB-015 R1, R2: the nearest enemy missile in range, one shot per period; a tie takes the lower id") {
	DefenceState s = Make();
	World w;
	w.units[5] = {0, 0, 0};
	w.ally[5] = 0;
	s.DefenderCreated(5, {{1, 1}});
	s.MissileCreated(40, 1, 1, MissileKind::Rocket);
	s.MissileCreated(41, 1, 1, MissileKind::Rocket);
	s.MissileCreated(42, 0, 1, MissileKind::Rocket);   // own side
	s.MissileCreated(43, 1, 1, MissileKind::Torpedo);  // other kind
	w.missiles[40] = {200, 0, 0};
	w.missiles[41] = {0, 0, 200};                      // the same distance: 40 wins
	w.missiles[42] = {10, 0, 0};
	w.missiles[43] = {10, 0, 0};
	Step(s, 100, StepValues{0.5f, 3}, w);
	KT1_CHECK(w.shots.size() == 1 && w.shots[0] == 40 && w.kills.size() == 1);
	KT1_CHECK_EQ(s.defenders[0].guns[0].ready, 100 + 30 + 3);
	Step(s, 110, StepValues{0.5f, 3}, w);
	KT1_CHECK_EQ(w.shots.size(), static_cast<size_t>(1));
	Step(s, 133, StepValues{0.5f, 3}, w);
	KT1_CHECK(w.shots.size() == 2 && w.shots[1] == 41);
}

KT1_CASE("DEF-SHOOTER-CAP", "PARITY:engine TrackToTarget (CAiAttackerImpl.cpp:1641): the missile says how many units shoot at it, as many as its health; the rest take the next") {
	const auto at = [](World& w, int32_t missiles) {
		for (int32_t u = 5; u < 8; ++u) { w.units[u] = {0, 0, 0}; w.ally[u] = 0; }
		for (int32_t m = 40; m < 40 + missiles; ++m) w.missiles[m] = {100.0f + static_cast<float>(m - 40), 0, 0};
	};
	const auto side = [](float health, int32_t missiles) {
		DefenceState s = Make();
		s.weapons[1].damage = 0;   // nothing dies: the shares alone show
		for (int32_t u = 5; u < 8; ++u) s.DefenderCreated(u, {{1, 1}});
		for (int32_t m = 40; m < 40 + missiles; ++m) s.MissileCreated(m, 1, health, MissileKind::Rocket);
		return s;
	};
	const auto shots = [&](float health, int32_t missiles) {
		World w;
		at(w, missiles);
		DefenceState s = side(health, missiles);
		Step(s, 100, StepValues{}, w);
		return w.shots;
	};
	KT1_CHECK((shots(1, 1) == std::vector<int32_t>{40}));
	KT1_CHECK((shots(2, 1) == std::vector<int32_t>{40, 40}));
	KT1_CHECK((shots(3, 1) == std::vector<int32_t>{40, 40, 40}));
	KT1_CHECK((shots(1, 3) == std::vector<int32_t>{40, 41, 42}));
	KT1_CHECK((shots(2, 3) == std::vector<int32_t>{40, 40, 41}));
	// a reloading defence keeps its place; one that is gone, or whose missile left its range, frees it
	World w;
	at(w, 1);
	DefenceState s = side(1, 1);
	Step(s, 100, StepValues{}, w);
	Step(s, 101, StepValues{}, w);
	KT1_CHECK(w.shots.size() == 1 && s.defenders[0].guns[0].target == 40);
	s.DefenderGone(5);
	Step(s, 102, StepValues{}, w);
	KT1_CHECK(w.shots.size() == 2 && s.defenders[0].unit == 6 && s.defenders[0].guns[0].target == 40);
	w.units[6] = {1000, 0, 0};
	Step(s, 103, StepValues{}, w);
	KT1_CHECK(w.shots.size() == 3 && s.defenders[0].guns[0].target == NONE && s.defenders[1].guns[0].target == 40);
	s.MissileGone(40);
	KT1_CHECK_EQ(s.defenders[1].guns[0].target, NONE);
}

KT1_CASE("DEF-RELOAD-KEEPS", "PARITY:engine (UnitWeapon.cpp:790-815, 3717-3738; CAcquireTargetTask.cpp:396): a defence switched off for its reload keeps its missile and its place; another finds none") {
	World w;
	w.units[5] = w.units[6] = {0, 0, 0};
	w.ally[5] = w.ally[6] = 0;
	w.missiles[40] = {100, 0, 0};
	DefenceState s = Make();
	s.weapons[1].damage = 0;
	s.weapons[1].releaseLead = 3;
	s.DefenderCreated(5, {{1, 1}});
	s.DefenderCreated(6, {{1, 1}});
	s.MissileCreated(40, 1, 1, MissileKind::Rocket);   // one shooter at a time
	for (int32_t f = 100; f < 130; ++f) Step(s, f, StepValues{}, w);
	KT1_CHECK_EQ(w.shots.size(), static_cast<size_t>(1));
	KT1_CHECK(s.defenders[0].guns[0].target == 40 && s.defenders[1].guns[0].target == NONE);
	Step(s, 130, StepValues{}, w);   // ready again: it is still the one that shoots
	KT1_CHECK_EQ(w.shots.size(), static_cast<size_t>(2));
	KT1_CHECK(s.defenders[1].guns[0].target == NONE);
	s.MissileGone(40);               // off, it takes no other; the one that is ready does
	s.MissileCreated(41, 1, 1, MissileKind::Rocket);
	w.missiles[41] = {100, 0, 0};
	Step(s, 131, StepValues{}, w);
	KT1_CHECK(s.defenders[0].guns[0].target == NONE && s.defenders[1].guns[0].target == 41);
}

KT1_CASE("DEF-RELEASE", "PARITY:lua/sim/weapons/DefaultProjectileWeapon.lua:912-924 TargetResetWhenReady: half a second after its shot a defence lets go, and another takes the missile") {
	World w;
	w.units[5] = w.units[6] = {0, 0, 0};
	w.ally[5] = w.ally[6] = 0;
	w.missiles[40] = {100, 0, 0};
	DefenceState s = Make();
	s.weapons[1].damage = 0;
	s.weapons[1].releaseLead = 3;
	s.weapons[1].releaseAfter = 15;
	s.DefenderCreated(5, {{1, 1}});
	s.DefenderCreated(6, {{1, 1}});
	s.MissileCreated(40, 1, 1, MissileKind::Rocket);
	for (int32_t f = 100; f < 115; ++f) Step(s, f, StepValues{}, w);
	KT1_CHECK_EQ(w.shots.size(), static_cast<size_t>(1));
	Step(s, 115, StepValues{}, w);
	KT1_CHECK_EQ(w.shots.size(), static_cast<size_t>(2));
	KT1_CHECK(s.defenders[0].guns[0].target == NONE && s.defenders[1].guns[0].target == 40);
}

KT1_CASE("DEF-RELEASE-SPREAD", "three defences that let go still take three missiles in one step, as their places say") {
	World w;
	for (int32_t u = 5; u < 8; ++u) { w.units[u] = {0, 0, 0}; w.ally[u] = 0; }
	for (int32_t m = 40; m < 43; ++m) w.missiles[m] = {100.0f + static_cast<float>(m - 40), 0, 0};
	DefenceState s = Make();
	s.weapons[1].damage = 0;
	s.weapons[1].releaseLead = 3;
	for (int32_t u = 5; u < 8; ++u) s.DefenderCreated(u, {{1, 1}});
	for (int32_t m = 40; m < 43; ++m) s.MissileCreated(m, 1, 1, MissileKind::Rocket);
	Step(s, 100, StepValues{}, w);
	KT1_CHECK((w.shots == std::vector<int32_t>{40, 41, 42}));
}

KT1_CASE("DEF-RELEASE-SCAN", "a gun that was off is back in time to look, so it fires when ready") {
	World w;
	w.units[5] = {0, 0, 0};
	w.ally[5] = 0;
	w.missiles[40] = {100, 0, 0};
	DefenceState s = Make();
	s.weapons[1].damage = 0;
	s.weapons[1].scan = 3;
	s.weapons[1].releaseLead = 3;
	s.DefenderCreated(5, {{1, 1}});
	s.MissileCreated(40, 1, 1, MissileKind::Rocket);
	int32_t first = 100;
	while (w.shots.empty() && first < 110) Step(s, first++, StepValues{}, w);
	--first;
	KT1_CHECK_EQ(w.shots.size(), static_cast<size_t>(1));
	for (int32_t f = first + 1; f < first + 30; ++f) Step(s, f, StepValues{}, w);
	KT1_CHECK_EQ(w.shots.size(), static_cast<size_t>(1));
	Step(s, first + 30, StepValues{}, w);
	KT1_CHECK_EQ(w.shots.size(), static_cast<size_t>(2));
}

KT1_CASE("DEF-RELEASE-ROSTER", "a silo defence whose gun is off after its shot says so until the lead before ready") {
	DefenceState s = Make();
	s.weapons[2].releaseLead = 3;
	s.DefenderCreated(5, {{1, 2}});
	KT1_CHECK(!s.RosterOff(5, 100, 0));
	KT1_CHECK_EQ(s.FireRoster(5, 100, 60), 1);
	KT1_CHECK(s.RosterOff(5, 101, 0) && s.RosterOff(5, 156, 0));
	KT1_CHECK(!s.RosterOff(5, 157, 0));
	KT1_CHECK(!s.RosterLetsGo(5, 120, 0));   // it keeps its missile
	s.weapons[2].releaseAfter = 15;
	KT1_CHECK(!s.RosterLetsGo(5, 114, 0) && s.RosterLetsGo(5, 115, 0) && !s.RosterLetsGo(5, 157, 0));
	s.weapons[2].releaseLead = -1;
	KT1_CHECK(!s.RosterOff(5, 101, 0));
}

KT1_CASE("DEF-SHOOTER-ONCE", "PARITY:engine (UnitWeapon.cpp:3717-3738): a unit counts once on a missile, whichever of its guns shoot at it; it holds the one it took when a nearer one comes") {
	World w;
	w.units[5] = w.units[6] = {0, 0, 0};
	w.ally[5] = w.ally[6] = 0;
	w.missiles[40] = {100, 0, 0};
	DefenceState s = Make();
	s.weapons[1].damage = 0;
	s.DefenderCreated(5, {{1, 1}, {2, 1}});
	s.DefenderCreated(6, {{1, 1}});
	s.MissileCreated(40, 1, 2, MissileKind::Rocket);
	Step(s, 100, StepValues{}, w);
	KT1_CHECK_EQ(w.shots.size(), static_cast<size_t>(3));   // both guns of 5 are one shooter, 6 the second
	s.MissileCreated(41, 1, 2, MissileKind::Rocket);
	w.missiles[41] = {10, 0, 0};
	w.shots.clear();
	Step(s, 130, StepValues{}, w);
	KT1_CHECK((w.shots == std::vector<int32_t>{40, 40, 40}));
}

KT1_CASE("DEF-FIRED-SHOWN", "every firing shows its muzzles and beam once, before the missile it kills is gone; none while the gun reloads") {
	DefenceState s = Make();
	World w;
	w.units[5] = {0, 0, 0};
	w.ally[5] = 0;
	s.weapons[1].shots = 2;
	s.DefenderCreated(5, {{3, 1}});
	s.MissileCreated(40, 1, 1, MissileKind::Rocket);
	w.missiles[40] = {100, 0, 0};
	Step(s, 100, StepValues{0.5f, 0}, w);
	KT1_CHECK(w.fired.size() == 1 && w.fired[0] == std::vector<int32_t>({5, 3, 1, 2, 40, 0}) && w.kills.size() == 1);
	s.MissileCreated(41, 1, 1, MissileKind::Rocket);
	w.missiles[41] = {100, 0, 0};
	Step(s, 101, StepValues{0.5f, 0}, w);
	KT1_CHECK_EQ(w.fired.size(), static_cast<size_t>(1));
	Step(s, 130, StepValues{0.5f, 0}, w);
	KT1_CHECK(w.fired.size() == 2 && w.fired[1][4] == 41);
}

KT1_CASE("DEF-OWN-CLOCK", "PARITY:units.nx2 UES0302_unit.bp:728, 784: each missile gun of a ship has its own rate of fire: two guns shoot twice a period, at a silo's missile too") {
	DefenceState s = Make();
	World w;
	w.units[5] = {0, 0, 0};
	w.ally[5] = 0;
	s.weapons[1].damage = s.weapons[2].damage = 0;
	s.DefenderCreated(5, {{1, 2}, {2, 2}, {3, 1}});   // two roster guns and one that is none
	s.MissileCreated(40, 1, 2, MissileKind::Rocket);   // two may shoot at it: one that takes a single shooter is refused to the unit's own other guns too (CAiAttackerImpl.cpp:1641)
	w.missiles[40] = {1000, 0, 0};                     // out of reach
	Step(s, 10, StepValues{}, w);
	KT1_CHECK(w.shots.empty());
	KT1_CHECK_EQ(s.FireRoster(5, 10, 60), 2);
	KT1_CHECK_EQ(s.FireRoster(5, 69, 60), 0);
	KT1_CHECK_EQ(s.RosterReady(5), 70);
	w.missiles[40] = {100, 0, 0};
	Step(s, 70, StepValues{}, w);
	KT1_CHECK_EQ(w.shots.size(), static_cast<size_t>(3));
	Step(s, 129, StepValues{}, w);                     // the third gun's 30 steps are over, the roster guns' 60 are not
	KT1_CHECK_EQ(w.shots.size(), static_cast<size_t>(4));
	KT1_CHECK_EQ(s.FireRoster(6, 10, 60), 0);          // no such unit
}

KT1_CASE("DEF-ROSTER-FLARE", "a gun that throws a flare at a silo's missile is handed over to launch it, not counted as a shot; its reload is spent alike") {
	DefenceState s = Make();
	s.weapons[1].roster = s.weapons[1].flare = s.weapons[1].launches = true;
	s.DefenderCreated(5, {{1, 2}, {2, 1}});   // a gun that shoots, and one that throws a flare
	std::vector<Gun> flares;
	KT1_CHECK_EQ(s.FireRoster(5, 10, 120, &flares), 1);
	KT1_CHECK(flares.size() == 1 && flares[0].weapon == 2 && flares[0].weaponDef == 1);
	KT1_CHECK_EQ(s.FireRoster(5, 129, 120, &flares), 0);
	KT1_CHECK_EQ(flares.size(), static_cast<size_t>(1));
	KT1_CHECK_EQ(s.FireRoster(5, 130, 120, &flares), 1);
	KT1_CHECK_EQ(flares.size(), static_cast<size_t>(2));
}

KT1_CASE("DEF-LOOK", "PARITY:lua.nx2 blueprints-weapons.lua:36-41: a gun with nothing to shoot at looks once every check interval, reloading or not; one that holds a missile fires as soon as it is ready") {
	int32_t looked = 0;
	for (int32_t from = 100; from < 112; ++from) {     // 12 steps: 0.4 s; a missile comes in at each step of one interval
		DefenceState s = Make();
		s.weapons[1].scan = 12;
		s.weapons[1].damage = 0;
		World w;
		w.units[5] = {0, 0, 0};
		w.ally[5] = 0;
		w.missiles[40] = {100, 0, 0};
		s.DefenderCreated(5, {{1, 1}});
		s.MissileCreated(40, 1, 1, MissileKind::Rocket);
		int32_t f = from;
		while (w.shots.empty() && f < from + 100) Step(s, f++, StepValues{}, w);
		KT1_CHECK(f - 1 >= from && f - 1 < from + 12 && (f - 1 + 5) % 12 == 0);
		looked += f - 1 - from;
		for (const int32_t shot = f - 1; f <= shot + 30; ++f) Step(s, f, StepValues{}, w);
		KT1_CHECK_EQ(w.shots.size(), static_cast<size_t>(2));   // the next leaves on the 30th step, at no look
	}
	KT1_CHECK_EQ(looked, 66);                          // each wait of 0 to 11 steps once
}

KT1_CASE("DEF-HEALTH-ROSTER", "07-026 CMB-015 v1 R4: a missile dies only when its health reaches 0; a roster defence needs its hits") {
	DefenceState s = Make();
	World w;
	w.units[5] = {0, 0, 0};
	w.ally[5] = 0;
	s.DefenderCreated(5, {{1, 1}});
	s.MissileCreated(40, 1, 3, MissileKind::Rocket);
	w.missiles[40] = {100, 0, 0};
	Step(s, 10, StepValues{0.5f, 0}, w);
	KT1_CHECK(w.kills.empty() && s.missiles[0].health == 2);
	// 07-026 (a): health 3.05 against a roster defence's 1.05 a hit: alive after hits 1-2, dies on the 3rd
	DefenceState r = Make();
	r.weapons[2].damage = 1.05f;
	r.DefenderCreated(6, {{1, 2}});
	w.units[6] = {0, 0, 0};
	w.ally[6] = 0;
	r.MissileCreated(40, 1, 3.05f, MissileKind::Rocket);
	Step(r, 10, StepValues{0.5f, 0}, w);
	KT1_CHECK(w.kills.empty() && r.missiles.size() == 1 && r.missiles[0].health > 0);
	KT1_CHECK_EQ(r.RosterReady(6), 70);
	Step(r, 69, StepValues{0.5f, 0}, w);   // its period has not run out
	KT1_CHECK_EQ(w.shots.size(), static_cast<size_t>(2));
	Step(r, 70, StepValues{0.5f, 0}, w);
	KT1_CHECK(w.kills.empty() && r.missiles.size() == 1 && r.missiles[0].health > 0);
	Step(r, 130, StepValues{0.5f, 0}, w);
	KT1_CHECK(w.kills.size() == 1 && r.missiles.empty());
}

KT1_CASE("DEF-HEALTH-TIERS", "07-026 CMB-015 v1 R4: no health dies on the first hit; 25500 against 30500 dies at once, 61000 survives one such hit and dies on the second") {
	{   // (b) health 0 against 0.52 a hit
		World w;
		DefenceState s = Make();
		s.weapons[1].damage = 0.52f;
		w.units[5] = {0, 0, 0};
		w.ally[5] = 0;
		s.DefenderCreated(5, {{1, 1}});
		s.MissileCreated(40, 1, 0, MissileKind::Rocket);
		w.missiles[40] = {100, 0, 0};
		Step(s, 10, StepValues{0.5f, 0}, w);
		KT1_CHECK(w.kills.size() == 1 && s.missiles.empty());
	}
	{
		DefenceState s = Make();   // (c) a strategic warhead against an anti-nuke hit
		s.weapons[1].damage = 30500;
		World v;
		v.units[5] = {0, 0, 0};
		v.ally[5] = 0;
		v.missiles[40] = {100, 0, 0};
		s.DefenderCreated(5, {{1, 1}});
		s.MissileCreated(40, 1, 25500, MissileKind::Rocket);
		Step(s, 10, StepValues{0.5f, 0}, v);
		KT1_CHECK(v.kills.size() == 1 && s.missiles.empty());
	}
	{
		DefenceState s = Make();   // (c) the experimental warhead: one 30500 hit is not enough
		s.weapons[1].damage = 30500;
		World v;
		v.units[5] = {0, 0, 0};
		v.ally[5] = 0;
		v.missiles[40] = {100, 0, 0};
		s.DefenderCreated(5, {{1, 1}});
		s.MissileCreated(40, 1, 61000, MissileKind::Rocket);
		Step(s, 10, StepValues{0.5f, 0}, v);
		KT1_CHECK(v.kills.empty() && s.missiles.size() == 1 && s.missiles[0].health == 30500);
		Step(s, 40, StepValues{0.5f, 0}, v);   // the gun's 30-step period has run
		KT1_CHECK(v.kills.size() == 1 && s.missiles.empty());
	}
}

KT1_CASE("DEF-REUSE", "07-001/002: pending callbacks retain their deadline, not a recycled source id") {
	DefenceState s = Make();
	s.DefenderCreated(5, {{1, 1}});
	s.defenders[0].guns[0].ready = 80;
	s.FlareCreated(1, 2, 5, 1);
	s.ChargeCreated(2, 2, 5, 1);
	s.ChargeCreated(3, 2, 6, 1);
	s.InterceptorCreated(Interceptor{7, 2, 5, 1, 4});
	s.MissileCreated(4, 1, 1, MissileKind::Rocket);
	s.missiles.front().killAt = 12;
	s.missiles.front().launcher = 5;
	s.DefenderGone(5);
	s.DefenderCreated(5, {{1, 1}});
	KT1_CHECK(s.defenders.size() == 1 && s.defenders[0].guns[0].ready == 0);
	KT1_CHECK(s.missiles.front().killAt == 12 && s.missiles.front().launcher == NONE);
	KT1_CHECK(s.flares.front().launcher == NONE && s.charges[0].launcher == NONE && s.charges[1].launcher == 6);
	KT1_CHECK(s.interceptors[0].launcher == NONE && s.interceptors[0].target == 4);
	s.MissileGone(4);
	KT1_CHECK_EQ(s.interceptors[0].target, NONE);
}

KT1_CASE("DEF-SAVE", "the missiles and guns come back; a gun of another def and a cut chunk are refused") {
	DefenceState s = Make();
	s.DefenderCreated(5, {{1, 1}, {3, 2}});
	s.DefenderCreated(9, {{1, 2}});
	s.defenders[0].guns[1].ready = 77;
	s.defenders[0].guns[1].target = 40;
	s.MissileCreated(40, 1, 3, MissileKind::Torpedo);
	s.MissileCreated(12, NONE, 1, MissileKind::Rocket);
	KT1::Core::Registry::Writer w;
	SaveDefence(s, w);
	const std::string bytes = w.Bytes();
	DefenceState o = Make();
	KT1::Core::Registry::Reader r(bytes);
	KT1_CHECK(LoadDefence(o, r) && r.Ok() && r.AtEnd());
	KT1::Core::Registry::Writer again;
	SaveDefence(o, again);
	KT1_CHECK(again.Bytes() == bytes && o.RosterReady(5) == 77 && o.missiles[0].projectile == 12);
	KT1_CHECK_EQ(o.defenders[0].guns[1].ready, 77);
	KT1_CHECK(o.defenders[0].guns[1].target == 40 && o.missiles[1].cap == 3 && o.missiles[0].cap == 1);
	DefenceState other;
	other.weapons.resize(2);
	other.defends = {false, true};
	KT1::Core::Registry::Reader r2(bytes);
	KT1_CHECK(!LoadDefence(other, r2));
	for (size_t cut = 0; cut < bytes.size(); ++cut) {
		const std::string part = bytes.substr(0, cut);
		KT1::Core::Registry::Reader rc(part);
		DefenceState x = Make();
		KT1_CHECK(!(LoadDefence(x, rc) && rc.Ok() && rc.AtEnd()));
	}
}

KT1_CASE("DEF-HOLD-FIRE-NO-INTERCEPT", "DS-000024: a defence on Hold Fire intercepts nothing on its own, as the original") {
	using KT1::Core::Defence::AutoIntercepts;
	KT1_CHECK(!AutoIntercepts(0));   // hold fire
	KT1_CHECK(AutoIntercepts(1) && AutoIntercepts(2) && AutoIntercepts(3));   // return fire, fire at will, at neutral
	KT1_CHECK(AutoIntercepts(-1));   // no state set: unchanged
}

KT1_CASE("DEFENCE-LOOK-TAG", "DS-000131: a look tag hides no missile or torpedo from its defence") {
	const auto of = [](const char* own, const char* plain, bool below = false, bool targetable = false) {
		return ClassifyMissile({own, plain, targetable, below});
	};
	KT1_CHECK(of("missile", "tms_h").rocket);
	KT1_CHECK(of("missile", "pls_a").rocket);                 // any look: the weapon's own class counts
	KT1_CHECK(of("torpedo", "trp_b", true).torpedo);
	KT1_CHECK(!of("torpedo", "trp_b", true).rocket);
	KT1_CHECK(!of("shell", "tms_c").rocket);                  // a shell drawn as a missile is no missile
	KT1_CHECK(!of("plasma", "pls_a").rocket);
	// unit data with no class of its own
	KT1_CHECK(of("", "missile").rocket);
	KT1_CHECK(!of("", "missile", true).rocket);
	KT1_CHECK(of("", "torpedo", true).torpedo);
	KT1_CHECK(of("", "tms_h").rocket);
	KT1_CHECK(of("", "trp_c", true).torpedo);
	KT1_CHECK(!of("", "pls_a").rocket);
	KT1_CHECK(of("", "", false, true).rocket);                // targetable
	const MissileClass none = of("", "");
	KT1_CHECK(!none.rocket && !none.torpedo);
}

KT1_CASE("DEF-TACTICAL-ONLY", "a missile marked not_tactical is no missile defence's target; a tactical one is") {
	KT1_CHECK(!ClassifyMissile({"missile", "missile", false, false, true}).rocket);
	KT1_CHECK(ClassifyMissile({"missile", "missile", false, false, false}).rocket);
	KT1_CHECK(ClassifyMissile({"missile", "missile", true, false, true}).rocket);   // targetable keeps it
}

KT1_CASE("DEF-SHOTS", "a defence that hits at once fires all the weapon's shots at the one nearest torpedo, for one reload; those left over are spent") {
	DefenceState s = Make();
	s.weapons[1] = DefenceWeapon{300, 30, 1, false, MissileKind::Torpedo, 1, 2};   // looks every step, two shots
	World w;
	w.units[5] = {0, 0, 0};
	w.ally[5] = 0;
	s.DefenderCreated(5, {{1, 1}});
	s.MissileCreated(40, 1, 0, MissileKind::Torpedo);   // no health: the first one kills it
	s.MissileCreated(41, 1, 0, MissileKind::Torpedo);
	w.missiles[40] = {200, 0, 0};
	w.missiles[41] = {100, 0, 0};
	Step(s, 100, StepValues{0.5f, 0}, w);
	KT1_CHECK(w.shots == std::vector<int32_t>({41, 41}));   // both at the nearest
	KT1_CHECK(w.kills == std::vector<int32_t>({41}));       // the spare one does not take the other torpedo
	KT1_CHECK_EQ(s.defenders[0].guns[0].ready, 130);        // one reload
	Step(s, 129, StepValues{0.5f, 0}, w);
	KT1_CHECK_EQ(w.shots.size(), static_cast<size_t>(2));
	Step(s, 130, StepValues{0.5f, 0}, w);
	KT1_CHECK(w.shots.size() == 4 && w.kills == std::vector<int32_t>({41, 40}));
}

KT1_CASE("DEF-SHOTS-DAMAGE", "a defence that hits at once deals each shot's own damage to the target") {
	DefenceState s = Make();
	s.weapons[1] = DefenceWeapon{300, 30, 1, false, MissileKind::Torpedo, 1, 2};   // looks every step, two shots
	World w;
	w.units[5] = {0, 0, 0};
	w.ally[5] = 0;
	s.DefenderCreated(5, {{1, 1}});
	s.MissileCreated(40, 1, 3, MissileKind::Torpedo);
	w.missiles[40] = {100, 0, 0};
	Step(s, 100, StepValues{0.5f, 0}, w);
	KT1_CHECK(w.kills.empty() && s.missiles[0].health == 1);   // two of its three
	Step(s, 130, StepValues{0.5f, 0}, w);
	KT1_CHECK(w.kills.size() == 1 && s.missiles.empty());
}
