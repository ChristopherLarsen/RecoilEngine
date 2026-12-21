/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Defence core cases: a torpedo defence's real interceptors. They fly, hit only the torpedo they were launched at, and miss.

#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Defence/DefenceSave.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Defence;

struct Body { float p[3] = {0, 0, 0}; float v[3] = {0, 0, 0}; };

class World final : public DefenceWorld {
public:
	std::map<int32_t, Body> bodies;       // projectiles, velocities a step
	Body muzzle;                          // where and how fast an interceptor leaves
	int32_t next = 100;
	std::vector<std::pair<int32_t, int32_t>> launched;   // (shot, missile)
	std::vector<int32_t> bursts, kills, killUnits;
	std::vector<std::pair<int32_t, int32_t>> lives;      // (projectile, steps)
	void Fly() { for (auto& [id, b] : bodies) for (int k = 0; k < 3; ++k) b.p[k] += b.v[k]; }
	float unitY = 0;
	bool UnitPosition(int32_t, float (&p)[3]) override { p[0] = p[2] = 0; p[1] = unitY; return true; }
	int32_t AllyTeam(int32_t) override { return 0; }
	bool Inactive(int32_t) override { return false; }
	bool MissilePosition(int32_t m, float (&p)[3]) override { float v[3]; return Motion(m, p, v); }
	int32_t PeriodOverride(int32_t) override { return NONE; }
	void Shot(int32_t, int32_t, int32_t) override {}
	void Kill(int32_t u, int32_t, int32_t m) override { kills.push_back(m); killUnits.push_back(u); bodies.erase(m); }
	void Lure(int32_t, int32_t) override {}
	float Random() override { return 0; }
	int32_t Launch(int32_t, int32_t, int32_t, int32_t shot, int32_t missile) override {
		launched.emplace_back(shot, missile);
		bodies[next] = muzzle;
		return next++;
	}
	bool Motion(int32_t id, float (&p)[3], float (&v)[3]) override {
		const auto it = bodies.find(id);
		if (it == bodies.end()) return false;
		for (int k = 0; k < 3; ++k) { p[k] = it->second.p[k]; v[k] = it->second.v[k]; }
		return true;
	}
	void SetVelocity(int32_t id, const float (&v)[3]) override { for (int k = 0; k < 3; ++k) bodies[id].v[k] = v[k]; }
	void SetLife(int32_t id, int32_t steps) override { lives.emplace_back(id, steps); }
	void Burst(int32_t id) override { bursts.push_back(id); bodies.erase(id); }
};

constexpr int32_t DEF = 1;

DefenceState Make() {
	DefenceState s;
	s.weapons.resize(2);
	s.defends.assign(2, false);
	s.weapons[DEF].range = 300;
	s.weapons[DEF].period = 30;
	s.weapons[DEF].damage = 2;
	s.weapons[DEF].kind = MissileKind::Torpedo;
	s.weapons[DEF].shots = 2;
	s.weapons[DEF].launches = true;
	s.defends[DEF] = true;
	return s;
}

StepValues Values() { return StepValues{0.5f, 0, 30}; }

// an interceptor already in flight, with the torpedo it was launched at
void Flying(DefenceState& s, World& w, int32_t id, int32_t target, Body b) {
	w.bodies[id] = b;
	Interceptor i;
	i.projectile = id;
	i.ally = 0;
	i.launcher = 5;
	i.weaponDef = DEF;
	i.target = target;
	for (int k = 0; k < 3; ++k) i.last[k] = b.p[k];
	i.wet = b.p[1] < 0;
	s.InterceptorCreated(i);
}

void Torpedo(DefenceState& s, World& w, int32_t id, Body b, float health = 0) {
	w.bodies[id] = b;
	s.MissileCreated(id, 1, health, MissileKind::Torpedo);
}

bool Near(float a, float b) { return std::abs(a - b) < 1e-3f; }
} // namespace

KT1_CASE("INTERCEPT-LAUNCH", "a firing launches one real interceptor from each muzzle at the nearest torpedo, for one reload, and kills nothing yet") {
	DefenceState s = Make();
	World w;
	w.muzzle = Body{{0, -8, 0}, {1, 0, 0}};
	s.DefenderCreated(5, {{3, DEF}});
	Torpedo(s, w, 40, Body{{200, -8, 0}});
	Torpedo(s, w, 41, Body{{100, -8, 0}});
	Step(s, 100, Values(), w);
	KT1_CHECK(w.launched == (std::vector<std::pair<int32_t, int32_t>>{{0, 41}, {1, 41}}));
	KT1_CHECK(w.kills.empty() && s.missiles.size() == 2);
	KT1_CHECK_EQ(s.interceptors.size(), static_cast<size_t>(2));
	KT1_CHECK(s.interceptors[0].projectile == 100 && s.interceptors[0].target == 41 && s.interceptors[0].launcher == 5 && s.interceptors[0].wet);
	KT1_CHECK_EQ(s.defenders[0].guns[0].ready, 130);
	Step(s, 129, Values(), w);
	KT1_CHECK_EQ(w.launched.size(), static_cast<size_t>(2));
	Step(s, 130, Values(), w);
	KT1_CHECK_EQ(w.launched.size(), static_cast<size_t>(4));
}

KT1_CASE("INTERCEPT-SEABED", "a walker's defence that fires from the seabed only is silent on land and at the waterline, and fires below the water") {
	DefenceState s = Make();
	s.weapons[DEF].seabedOnly = true;
	World w;
	w.muzzle = Body{{0, -8, 0}, {1, 0, 0}};
	s.DefenderCreated(5, {{3, DEF}});
	Torpedo(s, w, 40, Body{{200, -8, 0}});
	w.unitY = 12;
	Step(s, 100, Values(), w);
	w.unitY = 0;
	Step(s, 101, Values(), w);
	KT1_CHECK(w.launched.empty());
	KT1_CHECK_EQ(s.defenders[0].guns[0].ready, 0);   // no reload spent
	w.unitY = -20;
	Step(s, 102, Values(), w);
	KT1_CHECK_EQ(w.launched.size(), static_cast<size_t>(2));
}

KT1_CASE("INTERCEPT-MIN-RANGE", "a torpedo nearer than the minimum range is not shot at; one beyond it is") {
	DefenceState s = Make();
	s.weapons[DEF].minRange = 120;
	World w;
	s.DefenderCreated(5, {{1, DEF}});
	Torpedo(s, w, 40, Body{{119, -8, 0}});
	Step(s, 100, Values(), w);
	KT1_CHECK(w.launched.empty() && s.defenders[0].guns[0].ready == 0);
	Torpedo(s, w, 41, Body{{121, -8, 0}});
	Step(s, 101, Values(), w);
	KT1_CHECK(w.launched.size() == 2 && w.launched[0].second == 41);
}

KT1_CASE("INTERCEPT-HIT-OWN", "an interceptor passes through a torpedo it was not launched at and hits its own; both are spent, the launcher has the kill") {
	DefenceState s = Make();
	s.weapons[DEF].tracks = true;   // straight at its target
	s.weapons[DEF].turn = 1;
	s.weapons[DEF].speed = 8;
	World w;
	Torpedo(s, w, 40, Body{{24, -8, 0}});
	Torpedo(s, w, 41, Body{{80, -8, 0}});
	Flying(s, w, 100, 41, Body{{0, -8, 0}, {8, 0, 0}});
	Flying(s, w, 101, 41, Body{{0, -8, 200}, {0, 0, 0}});   // a second one, far off
	int32_t f = 100;
	for (; f < 106; ++f) { w.Fly(); Step(s, f, Values(), w); }
	KT1_CHECK(w.kills.empty() && w.bursts.empty());   // past 40, short of 41
	for (; f < 112; ++f) { w.Fly(); Step(s, f, Values(), w); }
	KT1_CHECK(w.bursts == std::vector<int32_t>({100}) && w.kills == std::vector<int32_t>({41}) && w.killUnits[0] == 5);
	KT1_CHECK(s.missiles.size() == 1 && s.missiles[0].projectile == 40);
	KT1_CHECK(s.interceptors.size() == 1 && s.interceptors[0].projectile == 101 && s.interceptors[0].target == NONE);
}

KT1_CASE("INTERCEPT-HEALTH", "a hit takes the interceptor's damage; a torpedo with more health flies on") {
	DefenceState s = Make();
	World w;
	Torpedo(s, w, 40, Body{{0, -8, 0}}, 3);
	Flying(s, w, 100, 40, Body{{0, -8, 0}});
	Step(s, 100, Values(), w);
	KT1_CHECK(w.bursts.size() == 1 && w.kills.empty() && s.interceptors.empty());
	KT1_CHECK(s.missiles.size() == 1 && s.missiles[0].health == 1);
	Flying(s, w, 101, 40, Body{{0, -8, 0}});
	Step(s, 101, Values(), w);
	KT1_CHECK(w.bursts.size() == 2 && w.kills.size() == 1 && s.missiles.empty());
}

KT1_CASE("INTERCEPT-TOLERANCE", "the hit reaches the slack, plus what the torpedo travels in a tenth of a second") {
	const auto hits = [](float off, float speed) {   // the torpedo off to the side, moving along z
		DefenceState s = Make();
		World w;
		Torpedo(s, w, 40, Body{{off, -40, 0}, {0, 0, speed}});
		Flying(s, w, 100, 40, Body{{0, -40, 0}});
		Step(s, 100, Values(), w);
		return !w.bursts.empty();
	};
	KT1_CHECK(hits(5.7f, 0) && !hits(5.85f, 0));       // sqrt(0.52) map units
	KT1_CHECK(hits(6.4f, 1) && !hits(6.6f, 1));        // 1 elmo a step at 30 steps: 3 elmos of travel
}

KT1_CASE("INTERCEPT-TRACKS", "a tracking interceptor turns at its rate at its own speed; with its target gone it lives half a second more") {
	DefenceState s = Make();
	s.weapons[DEF].tracks = true;
	s.weapons[DEF].turn = 0.2f;
	s.weapons[DEF].speed = 4;
	World w;
	Torpedo(s, w, 40, Body{{0, -8, 200}});
	Flying(s, w, 100, 40, Body{{0, -8, 0}, {1, 0, 0}});
	Step(s, 100, Values(), w);
	const float (&v)[3] = w.bodies[100].v;
	KT1_CHECK(Near(v[0], 4 * std::cos(0.2f)) && Near(v[1], 0) && Near(v[2], 4 * std::sin(0.2f)));
	for (int32_t f = 101; f < 110; ++f) Step(s, f, Values(), w);
	KT1_CHECK(Near(v[0], 0) && Near(v[2], 4));         // on to it, and no further
	s.MissileGone(40);
	Step(s, 110, Values(), w);
	Step(s, 111, Values(), w);
	KT1_CHECK(w.lives == (std::vector<std::pair<int32_t, int32_t>>{{100, 15}}));   // once
	KT1_CHECK(Near(v[2], 4));                          // straight on
}

KT1_CASE("INTERCEPT-CHARGE-FLIGHT", "a charge does not steer: it is held to its cap, falls after its delay, and gets no short life when its target is gone") {
	DefenceState s = Make();
	s.weapons[DEF].maxSpeed = 1;
	s.weapons[DEF].accelY = -0.1f;
	s.weapons[DEF].accelDelay = 2;
	World w;
	Torpedo(s, w, 40, Body{{0, -8, 200}});
	Flying(s, w, 100, 40, Body{{0, -20, 0}, {1.5f, 0, 0}});
	const float (&v)[3] = w.bodies[100].v;
	Step(s, 100, Values(), w);
	KT1_CHECK(Near(v[0], 1) && v[1] == 0 && v[2] == 0);
	Step(s, 101, Values(), w);
	KT1_CHECK(v[1] == 0);
	Step(s, 102, Values(), w);
	KT1_CHECK(v[1] < 0 && v[2] == 0 && Near(std::sqrt(v[0] * v[0] + v[1] * v[1]), 1));
	s.MissileGone(40);
	Step(s, 103, Values(), w);
	KT1_CHECK(w.lives.empty() && s.interceptors.size() == 1);
}

KT1_CASE("INTERCEPT-CHARGE-WATER", "a charge from above the water drops slowly from the surface; one launched under it keeps its way; neither comes out") {
	const auto fly = [](Body b, float accelY, float waterSpeed) {   // two steps: the second one is under water
		DefenceState s = Make();
		s.weapons[DEF].maxSpeed = 1;
		s.weapons[DEF].accelY = accelY;
		s.weapons[DEF].waterSpeed = waterSpeed;
		s.weapons[DEF].waterSink = 0.0625f;
		World w;
		Flying(s, w, 100, NONE, b);
		Step(s, 100, Values(), w);
		w.Fly();
		Step(s, 101, Values(), w);
		return std::make_pair(w.bodies[100], s.interceptors[0]);
	};
	const auto in = fly(Body{{0, 0.5f, 0}, {0.5f, -0.8f, 0}}, 0, 0.25f);
	KT1_CHECK(in.second.entered && in.second.wet && in.first.v[0] == 0 && in.first.v[1] == -0.0625f);
	const auto capped = fly(Body{{0, 0.5f, 0}, {0, -0.8f, 0}}, -0.5f, 0.25f);
	KT1_CHECK(Near(capped.first.v[1], -0.25f));        // held to the water cap
	const auto plain = fly(Body{{0, 0.5f, 0}, {0.5f, -0.8f, 0}}, 0, 0);
	KT1_CHECK(plain.second.wet && !plain.second.entered && Near(plain.first.v[0], 0.5f) && Near(plain.first.v[1], -0.8f));
	const auto below = fly(Body{{0, -20, 0}, {0.5f, 0, 0}}, 0, 0.25f);
	KT1_CHECK(!below.second.entered && Near(below.first.v[0], 0.5f));
	const auto rising = fly(Body{{0, -1, 0}, {0, 0.5f, 0}}, 0.1f, 0.25f);
	KT1_CHECK(rising.first.p[1] + rising.first.v[1] <= -UNDER_SURFACE + 1e-4f);
}

KT1_CASE("INTERCEPT-SAVE", "interceptors in flight come back byte-identically and still hit; one of a def that does not launch and a cut chunk are refused") {
	DefenceState s = Make();
	World w;
	Torpedo(s, w, 40, Body{{0, -8, 50}}, 1);
	Flying(s, w, 100, 40, Body{{0, -8, 0}, {0, 0, 1}});
	Flying(s, w, 101, NONE, Body{{9, -8, 0}});
	for (int32_t f = 100; f < 103; ++f) { w.Fly(); Step(s, f, Values(), w); }
	KT1_CHECK(s.interceptors[0].age == 3 && s.interceptors[1].lost);
	KT1::Core::Registry::Writer wr;
	SaveDefence(s, wr);
	const std::string bytes = wr.Bytes();
	DefenceState o = Make();
	KT1::Core::Registry::Reader r(bytes);
	KT1_CHECK(LoadDefence(o, r) && r.Ok() && r.AtEnd());
	KT1_CHECK(o.interceptors.size() == 2 && o.interceptors[0].target == 40 && o.interceptors[0].last[2] == s.interceptors[0].last[2]);
	KT1::Core::Registry::Writer again;
	SaveDefence(o, again);
	KT1_CHECK(again.Bytes() == bytes);
	w.bodies[40].p[2] = w.bodies[100].p[2];
	Step(o, 103, Values(), w);
	KT1_CHECK(w.kills == std::vector<int32_t>({40}) && w.bursts == std::vector<int32_t>({100}));
	DefenceState instant = Make();
	instant.weapons[DEF].launches = false;
	KT1::Core::Registry::Reader ri(bytes);
	KT1_CHECK(!LoadDefence(instant, ri));
	for (size_t cut = 0; cut < bytes.size(); ++cut) {
		const std::string part = bytes.substr(0, cut);
		KT1::Core::Registry::Reader rc(part);
		DefenceState x = Make();
		KT1_CHECK(!(LoadDefence(x, rc) && rc.Ok() && rc.AtEnd()));
	}
}
