/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core cases (LUA-FREE S22): cmb_projectiles.lua's call-ins: the target pins (the pass corridor is gone,
// HIT-CORR), the draws, the steering and the saved state.

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Core/Ballistics/Ballistics.h"
#include "Game/KT1/Core/Projectiles/ProjectileSave.h"
#include "Game/KT1/Core/Silo/MissilePath.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Projectiles;

struct U {
	V3 pos, vel; int32_t ally = 0; bool collides = true; bool dead = false;
	float sx = 20, sy = 12, sz = 40, cy = 0, cz = 0;   // the UnitBox the fake reports
	float heading = 0;
};
struct S { V3 pos, vel; ShotTarget target; float gravity = 0; V3 lag; };

class Field : public World {
public:
	std::map<int32_t, U> units;
	std::map<int32_t, S> shots;
	std::vector<float> draws;      // what Random gives, in order; then 0.5
	size_t drawn = 0;
	float groundHeight = -1000;    // what Ground gives
	bool ShotPosition(int32_t p, V3& v) override { if (!shots.count(p)) return false; v = shots[p].pos; return true; }
	bool ShotVelocity(int32_t p, V3& v) override { if (!shots.count(p)) return false; v = shots[p].vel; return true; }
	void SetShotVelocity(int32_t p, const V3& v) override { shots[p].vel = v; shots[p].lag = {}; }
	void StepShotVelocity(int32_t p, const V3& v, float ceiling) override { S& s = shots[p]; s.lag = LagOf(StartOf(s.vel, s.lag), v, s.pos.y, ceiling); s.vel = v; }
	void Move(int32_t p) {         // the engine's move of a step, CProjectile::MoveByMean
		S& s = shots[p];
		const V3 d = MeanMove(StartOf(s.vel, s.lag), s.vel);
		s.pos = {s.pos.x + d.x, s.pos.y + d.y, s.pos.z + d.z};
		s.lag = {};
	}
	void SetShotGravity(int32_t p, float g) override { shots[p].gravity = g; }
	ShotTarget TargetOf(int32_t p) override { return shots[p].target; }
	int32_t replacement = NONE;
	int32_t asks = 0;
	int32_t Retarget(int32_t) override { ++asks; return replacement; }
	bool launcherGone = false;
	bool LauncherGone(int32_t) override { return launcherGone; }
	std::set<int32_t> spent;       // these have hit and are fading
	bool ShotSpent(int32_t p) override { return spent.count(p) != 0; }
	int32_t ttl = -1;              // what ShotTtl gives
	int32_t ShotTtl(int32_t) override { return ttl; }
	void SetShotTtl(int32_t, int32_t steps) override { ttl = steps; }
	bool UnitValid(int32_t u) override { return units.count(u) != 0; }
	bool UnitDead(int32_t u) override { return units[u].dead; }
	bool UnitPosition(int32_t u, V3& v) override { if (!units.count(u)) return false; v = units[u].pos; return true; }
	bool UnitMid(int32_t u, V3& v) override { return UnitPosition(u, v); }
	bool UnitVelocity(int32_t u, V3& v) override { v = units[u].vel; return true; }
	int32_t AllyTeam(int32_t u) override { return units.count(u) ? units[u].ally : NONE; }
	float Radius(int32_t) override { return 8; }
	float Heading(int32_t u) override { return units.count(u) ? units[u].heading : 0; }
	void UnitBox(int32_t u, float& sx, float& sy, float& sz, float& cy, float& cz) override {
		if (!units.count(u)) { sx = 20; sy = 12; sz = 40; cy = 0; cz = 0; return; }
		const U& t = units[u];
		sx = t.sx; sy = t.sy; sz = t.sz; cy = t.cy; cz = t.cz;
	}
	bool Passable(int32_t) override { return true; }
	void UnitsInCylinder(float, float, float, std::vector<int32_t>& out) override { out.clear(); for (const auto& kv : units) out.push_back(kv.first); }
	bool Collides(int32_t u) override { return units[u].collides; }
	void SetCollides(int32_t u, bool on) override { units[u].collides = on; }
	float Ground(float, float) override { return groundHeight; }
	float Random() override { return drawn < draws.size() ? draws[drawn++] : 0.5f; }
	ProjectileState* callbackState = nullptr;
	std::vector<int32_t> callbacks;
	void Detonate(int32_t id) override {
		callbacks.push_back(id);
		if (callbackState == nullptr || id != 10) return;
		const int32_t def = callbackState->flights.at(12).def;
		callbackState->Destroyed(10, *this);
		callbackState->Destroyed(11, *this);
		callbackState->Destroyed(12, *this);
		callbackState->Created(12, 1, def, 2, *this);
	}
};

constexpr int32_t DIRECT = 1, MISSILE = 2, SHELL = 3, TORPEDO = 4, POINT = 5;

ProjectileState Make() {
	ProjectileState s;
	s.trig = {[](float a) { return std::sin(a); }, [](float a) { return std::cos(a); }, [](float a) { return std::acos(a); },
		[](float a) { return std::atan(a); }, [](float a, float b) { return std::pow(a, b); }, 3.14159265f,
		[](float a) { return std::log(a); }};
	Values& v = s.values;
	v.elmosPerMu = 8; v.stepsPerSecond = 30; v.stepsPerTick = 3; v.sweepSteps = 30;
	v.waterLevel = -4; v.groundClearance = 4; v.zeroTurn = 0.01f; v.shellGravity = 0.1f;
	v.hasTorpDrop = true; v.entryStopTicks = 2; v.sinkDepth = 1; v.runDepth = 2; v.ramp = {{2, 0}, {6, 4}};
	s.specs.resize(6);
	s.specs[DIRECT].direct = true;
	Spec m;
	m.flight = m.steer = true; m.turn = 0.1f; m.speed = 4; m.zig = 10; m.zigEvery = 5; m.lostLife = 15;
	s.specs[MISSILE] = m;
	Spec h;
	h.flight = h.high = h.lead = true; h.speed = 4; h.gravity = 0.25f;
	s.specs[SHELL] = h;
	Spec t = m;
	t.water = t.under = true; t.zig = 0;
	s.specs[TORPEDO] = t;
	Spec p = m;
	p.ground = true; p.groundSpread = 1; p.groundMargin = 0; p.zig = 0;
	s.specs[POINT] = p;
	return s;
}

std::string Bytes(const ProjectileState& s) {
	KT1::Core::Registry::Writer w;
	SaveProjectiles(s, w);
	return w.Bytes();
}

bool Loads(const std::string& bytes, ProjectileState& s) {
	KT1::Core::Registry::Reader r(bytes);
	return LoadProjectiles(s, r) && r.Ok() && r.AtEnd();
}

bool Near(float a, float b, float eps) { return std::abs(a - b) <= eps; }
} // namespace

KT1_CASE("PRJ-LOAD-DRAW", "01-039: loaded effects retain balanced renderer creation and retirement events") {
	struct Effect { bool createMe, deleteMe; int count = 0; };
	Effect live{false, false}, retiring{false, true}, newEffect{true, false}, shortLived{true, true};
	std::vector<Effect*> effects{&live, nullptr, &retiring, &newEffect, &shortLived};
	RestoreDrawEntries(effects, [](Effect* e) { ++e->count; });
	KT1_CHECK(live.count == 1 && retiring.count == 1 && newEffect.count == 0 && shortLived.count == 0);
	for (Effect* e: effects) {
		if (!e) continue;
		if (e->createMe) ++e->count;
		if (e->deleteMe) --e->count;
	}
	KT1_CHECK(live.count == 1 && retiring.count == 0 && newEffect.count == 1 && shortLived.count == 0);
}

KT1_CASE("HIT-CORR-ENEMY", "owner 2026-12-18, PARITY:faf-re projectile vs unit: an enemy on the shot's path keeps colliding; no unit is made to pass") {
	ProjectileState s = Make();
	Field w;
	w.units[1] = {{0, 0, 0}, {}, 0};
	w.units[2] = {{200, 0, 0}, {}, 1};    // the target
	w.units[3] = {{100, 0, 5}, {}, 1};    // an enemy on the line: the original hits it
	w.units[4] = {{100, 0, 60}, {}, 1};   // off it
	w.units[5] = {{50, 0, 0}, {}, 0};     // own side: left to the engine's CollideFriendly
	w.shots[10] = {{0, 0, 0}, {5, 0, 0}, {2, {}}};
	s.Created(10, 1, DIRECT, 1, w);
	KT1_CHECK(w.units[3].collides && w.units[4].collides && w.units[5].collides && w.units[2].collides);
	KT1_CHECK(s.passes.empty() && s.origCollide.empty() && s.passList.at(10).list.empty() && s.pins.at(2) == 1);
	w.units[3].collides = false;   // the unit's own setting is never overwritten
	s.Destroyed(10, w);
	KT1_CHECK(!w.units[3].collides && w.units[2].collides);
	KT1_CHECK(s.passes.empty() && s.pins.empty() && s.origCollide.empty() && s.passList.empty());
}

KT1_CASE("HIT-CORR-OLD-SAVE", "a pass from a save made before HIT-CORR still gives the unit its own flag back when the shot ends") {
	ProjectileState s = Make();
	Field w;
	w.units[2] = {{200, 0, 0}, {}, 1};
	w.units[3] = {{100, 0, 5}, {}, 1};
	s.passList[10] = Pass{{3}, 2};
	s.passes[3] = 1;
	s.pins[2] = 1;
	s.origCollide[3] = true;
	w.units[3].collides = false;   // as the older build left it
	s.Destroyed(10, w);
	KT1_CHECK(w.units[3].collides && s.passes.empty() && s.pins.empty() && s.origCollide.empty() && s.passList.empty());
}

KT1_CASE("PRJ-GONE-BY-UNIT", "kt1ruledirect 4: a unit's end that looks at its own passes alone leaves the same state as the walk over all, also with recycled ids, an older save's lists and after a load") {
	namespace Move = KT1::Core::Move;
	const Move::SpeedChoices before = Move::matchSpeed;
	ProjectileState plain = Make(), fast = Make();
	Field a, b;
	uint32_t seed = 7;
	const auto roll = [&seed](uint32_t n) { seed = seed * 1664525u + 1013904223u; return static_cast<int32_t>((seed >> 8) % n); };
	const auto both = [&](const auto& step) {
		Move::matchSpeed.ruleDirect = 0;
		step(plain, a);
		Move::matchSpeed.ruleDirect = Move::RULE_DEATHS;
		step(fast, b);
	};
	for (int32_t u = 0; u < 12; ++u) a.units[u] = b.units[u] = {{static_cast<float>(u * 20), 0, 0}, {}, u % 2};
	bool same = true;
	int32_t cleared = 0;
	for (int32_t i = 0; i < 4000; ++i) {
		const int32_t what = roll(10), pro = roll(40), unit = roll(12), other = roll(12);
		if (what < 6) both([&](ProjectileState& s, Field& w) {
			w.shots[pro] = {{0, 0, 0}, {5, 0, 0}, {unit, {}}};
			s.Created(pro, 1, DIRECT, i, w);
		});
		else if (what < 8) both([&](ProjectileState& s, Field& w) { s.Destroyed(pro, w); });
		else {
			cleared += static_cast<int32_t>(plain.pins.count(unit));
			both([&](ProjectileState& s, Field&) { s.UnitGone(unit); });
		}
		if (i % 500 == 499) both([&](ProjectileState& s, Field&) {   // an older save's pass, then a load
			if (const auto it = s.passList.find(pro); it != s.passList.end() && it->second.list.empty()) { it->second.list = {other}; ++s.passes[other]; }
			ProjectileState loaded = Make();
			if (Loads(Bytes(s), loaded)) s = std::move(loaded);
		});
		same = same && Bytes(plain) == Bytes(fast);
	}
	Move::matchSpeed = before;
	KT1_CHECK(same && cleared > 100);
}

KT1_CASE("PRJ-REUSE", "recycling entity ids before the sweep cannot transfer cached flags across instances or saves") {
	ProjectileState s = Make();
	Field w;
	w.units[1] = {{0, 0, 0}, {}, 0};
	w.units[2] = {{200, 0, 0}, {}, 1};
	w.units[3] = {{100, 0, 0}, {}, 1};
	w.shots[10] = {{0, 0, 0}, {5, 0, 0}, {2, {}}};
	s.Created(10, 1, DIRECT, 1, w);
	s.Created(10, 1, DIRECT, 2, w);   // missed destruction of the first instance
	KT1_CHECK(s.passes.empty() && s.pins.at(2) == 1);
	s.UnitGone(2);
	KT1_CHECK(s.passList.at(10).list.empty() && s.passList.at(10).target == NONE);
	KT1_CHECK(s.passes.empty() && s.pins.empty() && s.origCollide.empty());
	ProjectileState restored = Make();
	KT1_CHECK(Loads(Bytes(s), restored));
	w.units[3].collides = false;  // the new occupant's own setting
	w.shots[11] = w.shots[10];
	restored.Created(11, 1, DIRECT, 3, w);
	restored.Destroyed(10, w);
	KT1_CHECK(restored.passes.empty() && restored.pins.at(2) == 1);
	restored.Destroyed(11, w);
	KT1_CHECK(!w.units[3].collides && restored.pins.empty() && restored.origCollide.empty());
	restored.flights[10].def = MISSILE;
	restored.Created(10, 1, DIRECT, 4, w);
	KT1_CHECK(restored.flights.empty());
}

KT1_CASE("PRJ-GUIDED", "CMB-005: three draws a weave, the turn cap, a dead target flies on; a gone shot is dropped") {
	ProjectileState s = Make();
	Field w;
	w.units[2] = {{400, 50, 0}, {0, 0, 0}, 1};
	w.shots[10] = {{0, 50, 0}, {0, 0, 4}, {2, {}}};
	w.draws = {0.5f, 0.5f, 1.0f};
	s.Created(10, 1, MISSILE, 1, w);
	s.GameFrame(1, w);
	KT1_CHECK(w.drawn == 3 && s.flights[10].off.z == 10 && s.flights[10].off.x == 0 && *s.flights[10].nextZig == 6);
	KT1_CHECK(w.shots[10].vel.x > 0.2f && w.shots[10].vel.x < 0.45f);   // at most about 0.1 rad x speed 4
	s.GameFrame(2, w);
	KT1_CHECK(w.drawn == 3);
	w.units[2].dead = true;
	const V3 before = w.shots[10].vel;
	s.GameFrame(7, w);
	KT1_CHECK(s.flights[10].lost && std::fabs(w.shots[10].vel.x - before.x) < 1e-5f);
	w.shots.erase(10);
	s.GameFrame(8, w);
	KT1_CHECK(s.flights.empty());
}

KT1_CASE("PRJ-SPENT", "a shot that has hit and only fades is steered no more: it stays where it hit") {
	ProjectileState s = Make();
	Field w;
	w.units[2] = {{400, 50, 0}, {0, 0, 0}, 1};
	w.shots[10] = {{0, 50, 0}, {0, 0, 4}, {2, {}}};
	s.Created(10, 1, MISSILE, 1, w);
	s.GameFrame(1, w);
	KT1_CHECK(s.flights.size() == 1 && w.shots[10].vel.x > 0);
	w.spent.insert(10);
	w.shots[10].vel = {};
	s.GameFrame(2, w);
	const V3 v = w.shots[10].vel;
	KT1_CHECK(s.flights.empty() && v.x == 0 && v.y == 0 && v.z == 0);
}

KT1_CASE("PRJ-OWN-TURN", "a turn rate set on one shot replaces its weapon's, for that shot only, and survives a save") {
	const auto turned = [&testCase](std::optional<float> turn, bool saved) {
		ProjectileState s = Make();
		Field w;
		w.units[2] = {{400, 50, 0}, {0, 0, 0}, 1};
		w.shots[10] = {{0, 50, 0}, {0, 0, 4}, {2, {}}};
		w.draws = {0.5f, 0.5f, 0.5f};
		s.Created(10, 1, MISSILE, 1, w);
		s.flights[10].turn = turn;
		if (saved) {
			ProjectileState o = Make();
			KT1_CHECK(Loads(Bytes(s), o) && o.flights[10].turn == turn);
			s = o;
		}
		s.GameFrame(1, w);
		return w.shots[10].vel.x;
	};
	const float own = turned(std::nullopt, false), wide = turned(0.4f, false);
	KT1_CHECK(own < 0.45f && wide > 1.2f && wide < 1.8f);   // at most about 0.4 rad x speed 4
	KT1_CHECK(turned(0.4f, true) == wide && turned(std::nullopt, true) == own);
}

KT1_CASE("PRJ-TURN-LOSS", "PARITY:BAL-TRACK: a turn costs a shot with acceleration speed, which it makes up again; one without keeps its speed") {
	const auto fly = [](float accel, int32_t steps) {
		ProjectileState s = Make();
		s.specs[MISSILE].zig = 0;
		s.specs[MISSILE].accel = accel;
		s.specs[MISSILE].top = accel > 0 ? 4.0f : 0.0f;
		Field w;
		w.units[2] = {{4000, 50, 0}, {}, 1};
		w.shots[10] = {{0, 50, 0}, {0, 0, 4}, {2, {}}};
		s.Created(10, 1, MISSILE, 1, w);
		for (int32_t k = 1; k <= steps; ++k) s.GameFrame(k, w);
		const V3 v = w.shots[10].vel;
		return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
	};
	const float one = 4 * std::pow(std::cos(0.3f), 1.0f / 3) + 0.01f;
	KT1_CHECK(std::fabs(fly(0.01f, 1) - one) < 1e-3f);
	KT1_CHECK(fly(0.01f, 10) < fly(0.01f, 1) && fly(0.01f, 300) > 3.999f);
	KT1_CHECK(std::fabs(fly(0, 10) - 4) < 1e-3f);
}

KT1_CASE("PRJ-OWN-DRAW", "PARITY:engine (Projectile.cpp:403-405): a shot's turn rate and acceleration are drawn once, evenly to either side, where its data gives a range; without one it starts as every other") {
	const auto made = [&testCase](float turnRandom, float accelRandom) {
		ProjectileState s = Make();
		Spec& m = s.specs[MISSILE];
		m.zig = 0;
		m.turn = 0.2f; m.accel = 0.05f; m.top = 8;
		m.turnRandom = turnRandom;
		m.accelRandom = accelRandom;
		Field w;
		w.units[2] = {{4000, 50, 0}, {}, 1};
		w.shots[10] = {{0, 50, 0}, {4, 0, 0}, {2, {}}};
		w.draws = {1, 0};
		s.Created(10, 1, MISSILE, 1, w);
		KT1_CHECK(w.shots[10].vel.x == 4 && w.shots[10].vel.z == 0);   // no spread in speed or heading
		return s.flights.at(10);
	};
	const Flight plain = made(0, 0), own = made(0.1f, 0.02f);
	KT1_CHECK(!plain.turn && !plain.accel);
	KT1_CHECK(own.turn && Near(*own.turn, 0.3f, 1e-6f));
	KT1_CHECK(own.accel && Near(*own.accel, 0.03f, 1e-6f));
}

KT1_CASE("PRJ-PUSH", "an unguided shot with its own acceleration starts at its speed and gains to its top speed, on its heading") {
	ProjectileState s = Make();
	s.specs[MISSILE].steer = false;
	s.specs[MISSILE].push = true;
	s.specs[MISSILE].zig = 0;
	s.specs[MISSILE].speed = 1;
	s.specs[MISSILE].accel = 0.5f;
	s.specs[MISSILE].top = 2.2f;
	Field w;
	w.shots[10] = {{0, 50, 0}, {0, 0, 2.2f}, {NONE, {}}};
	s.Created(10, 1, MISSILE, 1, w);
	KT1_CHECK(std::fabs(w.shots[10].vel.z - 1) < 1e-4f);
	s.GameFrame(1, w);
	KT1_CHECK(std::fabs(w.shots[10].vel.z - 1.5f) < 1e-4f);
	for (int k = 2; k <= 5; ++k) s.GameFrame(k, w);
	KT1_CHECK(std::fabs(w.shots[10].vel.z - 2.2f) < 1e-4f && w.shots[10].vel.x == 0);
}

KT1_CASE("PRJ-PUSH-NEAR", "a shot that gains its own speed leaves slower at a near target, and the gun leads by the speed it leaves with (DRLK001_unit.bp:229-230)") {
	ProjectileState s = Make();
	Spec& m = s.specs[MISSILE];
	m.steer = false; m.push = m.straight = true; m.zig = 0;
	m.speed = 2; m.accel = 0.5f; m.top = 5; m.reduceDist = 240;
	Field w;
	w.units[2] = {{0, 50, 60}, {}, 1};
	w.shots[10] = {{0, 50, 0}, {0, 0, 5}, {2, {}}};
	s.Created(10, 1, MISSILE, 1, w);
	KT1_CHECK(Near(w.shots[10].vel.z, 1, 1e-4f));   // a quarter of the distance: half the speed
	w.units[2] = {{0, 50, 300}, {}, 1};
	w.shots[11] = {{0, 50, 0}, {0, 0, 5}, {2, {}}};
	s.Created(11, 1, MISSILE, 1, w);
	KT1_CHECK(Near(w.shots[11].vel.z, 2, 1e-4f));
	w.units[2] = {{0, 50, 300}, {1, 0, 0}, 1};
	w.shots[12] = {{0, 50, 0}, {0, 0, 5}, {2, {}}};
	s.Created(12, 1, MISSILE, 1, w);
	KT1_CHECK(Near(std::hypot(w.shots[12].vel.x, w.shots[12].vel.z), 2, 1e-4f) && Near(w.shots[12].vel.x, 0.8944f, 1e-3f));   // one step of lead: 150 steps to where it is, 150 across against 300
}

KT1_CASE("PRJ-MEAN-MOVE", "PARITY:faf-re projectile/Projectile.cpp:900-903: a shot moves by the mean of the velocity it had and the one it has now, whether it gains speed or turns; a velocity it is given counts whole") {
	const auto start = [](bool steer) {
		ProjectileState s = Make();
		Spec& m = s.specs[MISSILE];
		m.zig = 0; m.steer = steer; m.push = !steer;
		m.speed = 1; m.accel = 0.5f; m.top = 2.2f; m.turn = 0.2f;
		return s;
	};
	ProjectileState s = start(false);
	Field w;
	w.shots[10] = {{0, 50, 0}, {0, 0, 2.2f}, {NONE, {}}};
	s.Created(10, 1, MISSILE, 1, w);
	KT1_CHECK(w.shots[10].lag.z == 0 && Near(w.shots[10].vel.z, 1, 1e-4f));   // cut to its launch speed: given
	float at = 0;
	for (const float move : {1.25f, 1.75f, 2.1f, 2.2f}) {   // 1, 1.5, 2, 2.2, 2.2
		s.GameFrame(1, w);
		w.Move(10);
		at += move;
		KT1_CHECK(Near(w.shots[10].pos.z, at, 1e-4f));
	}
	// a turn: half of the move goes along the old heading
	ProjectileState t = start(true);
	t.specs[MISSILE].accel = 0;
	Field v;
	v.units[2] = {{4000, 50, 0}, {}, 1};
	v.shots[10] = {{0, 50, 0}, {0, 0, 4}, {2, {}}};
	t.Created(10, 1, MISSILE, 1, v);
	t.GameFrame(1, v);
	const V3 now = v.shots[10].vel;
	v.Move(10);
	KT1_CHECK(now.x > 0.5f && Near(v.shots[10].pos.x, now.x / 2, 1e-4f) && Near(v.shots[10].pos.z, (4 + now.z) / 2, 1e-4f));
	// two changes in one step still start from the velocity before the step; a ceiling holds the move, not the velocity
	v.SetShotVelocity(10, {0, 2, 0});
	v.shots[10].pos = {0, -3, 0};
	v.StepShotVelocity(10, {0, 4, 0}, NO_CEILING);
	v.StepShotVelocity(10, {0, 6, 0}, NO_CEILING);
	KT1_CHECK(Near(StartOf(v.shots[10].vel, v.shots[10].lag).y, 2, 1e-5f));
	v.StepShotVelocity(10, {0, 6, 0}, -1);
	v.Move(10);
	KT1_CHECK(Near(v.shots[10].pos.y, -1, 1e-5f) && v.shots[10].vel.y == 6);
}

KT1_CASE("PRJ-UNDER-LIMITS", "PARITY:BAL-WATER: a shot kept under water never comes within 0.01 mu of the surface, whatever it aims at or once it has lost its target") {
	for (const bool dead : {false, true}) {
		ProjectileState s = Make();
		s.values.hasTorpDrop = false;
		s.specs[TORPEDO].turn = 0.3f;
		Field w;
		w.units[2] = {{60, 100, 0}, {}, 1};
		w.shots[10] = {{0, -20, 0}, {0, 4, 0}, {2, {}}};
		s.Created(10, 1, TORPEDO, 1, w);
		w.units[2].dead = dead;
		for (int32_t k = 1; k <= 40; ++k) {
			s.GameFrame(k, w);
			w.Move(10);
			KT1_CHECK(w.shots[10].pos.y <= -0.08f + 1e-4f);
		}
	}
}

KT1_CASE("PRJ-REFERENCE-REUSE", "07-027: losing a unit clears the old reference even without a pass list") {
	ProjectileState s = Make();
	Field w;
	w.units[2] = {{400, 50, 0}, {}, 1};
	w.shots[10] = {{0, 50, 0}, {0, 0, 4}, {2, {}}};
	w.draws = {0.5f, 0.5f, 0.5f};
	s.Created(10, 1, MISSILE, 1, w);
	s.UnitGone(2);
	ProjectileState restored = Make();
	KT1_CHECK(Loads(Bytes(s), restored));
	w.units[2] = {{100, 50, 0}, {}, 0};
	restored.GameFrame(2, w);
	const Flight& f = restored.flights.at(10);
	KT1_CHECK(f.unit == Flight::DETACHED && f.lost && !f.lastAim && w.drawn == 0);
	w.units[3] = {{300, 50, 0}, {}, 1};
	w.replacement = 3;
	restored.GameFrame(4, w);
	KT1_CHECK(f.unit == Flight::DETACHED && w.asks == 0);   // it asks one tick after the loss
	restored.GameFrame(5, w);
	KT1_CHECK(f.unit == 3 && !f.lost && w.asks == 1);
}

KT1_CASE("PRJ-FOLLOWERS", "a unit's end lets go of exactly the flights that follow it, whoever turned them and after a load") {
	ProjectileState s = Make();
	Field w;
	for (int32_t u = 2; u < 8; ++u) w.units[u] = {{400.0f + u, 50, 0}, {}, 1};
	uint32_t seed = 7;
	const auto roll = [&seed](uint32_t n) { seed = seed * 1664525u + 1013904223u; return (seed >> 16) % n; };
	int32_t next = 10, letGo = 0;
	for (int32_t step = 1; step < 3000; ++step) {
		const int32_t unit = 2 + roll(6);
		switch (roll(8)) {
			case 0: case 1: case 2:
				w.draws.assign(8, 0.5f);
				w.drawn = 0;
				w.shots[next] = {{0, 50, 0}, {0, 0, 4}, {unit, {}}};
				s.Created(next++, 1, MISSILE, step, w);
				break;
			case 3: case 4:   // a lure or a script turns a flight
				if (!s.flights.empty()) {
					auto it = s.flights.begin();
					std::advance(it, roll(s.flights.size()));
					s.Follow(it->first, it->second, unit);
				}
				break;
			case 5:
				if (!s.flights.empty()) s.Destroyed(s.flights.begin()->first, w);
				break;
			case 6: {
				std::map<int32_t, int32_t> want;
				for (const auto& [pro, f] : s.flights) {
					want[pro] = f.unit == unit ? Flight::DETACHED : f.unit;
					letGo += f.unit == unit;
				}
				s.UnitGone(unit);
				bool same = want.size() == s.flights.size();
				for (const auto& [pro, f] : s.flights) same = same && want.at(pro) == f.unit;
				KT1_CHECK(same);
			} break;
			default:
				if (step % 5 == 0) {
					ProjectileState restored = Make();
					KT1_CHECK(Loads(Bytes(s), restored));
					s = restored;
				}
		}
	}
	KT1_CHECK(letGo > 300);
}

KT1_CASE("PRJ-LOST-EXPIRES", "a tracking shot whose target is gone asks its weapon once, a tick later; with no new target it explodes in place 0.5 s after that") {
	const auto fly = [&testCase](int32_t def, bool save, int32_t last, Field& w) {
		ProjectileState s = Make();
		w.units[2] = {{4000, def == TORPEDO ? -40.0f : 50.0f, 0}, {}, 1};
		w.shots[10] = {{0, def == TORPEDO ? -40.0f : 50.0f, 0}, {4, 0, 0}, {2, {}}};
		s.Created(10, 1, def, 1, w);
		s.GameFrame(1, w);
		w.units[2].dead = true;
		for (int32_t k = 2; k <= last; ++k) {   // lost at 2, asks at 5
			if (k == 9) s.UnitGone(2);          // the dead unit leaves the game: nothing starts again
			if (save && (k == 4 || k == 12)) {
				ProjectileState o = Make();
				KT1_CHECK(Loads(Bytes(s), o));
				s = o;
			}
			s.GameFrame(k, w);
		}
		return s;
	};
	for (const int32_t def : {MISSILE, TORPEDO}) for (const bool save : {false, true}) {
		Field early, late;
		KT1_CHECK(fly(def, save, 19, early).flights.at(10).lost && early.callbacks.empty() && early.asks == 1);
		fly(def, save, 60, late);
		KT1_CHECK(late.callbacks == std::vector<int32_t>{10} && late.asks == 1);
		Field at;
		fly(def, save, 20, at);
		KT1_CHECK(at.callbacks.size() == 1);
	}
	Field orphan;   // its launcher is dead: it flies out its own life
	orphan.launcherGone = true;
	fly(MISSILE, false, 60, orphan);
	KT1_CHECK(orphan.callbacks.empty() && orphan.asks == 0);
	Field again;    // a new target: no end
	again.units[3] = {{4000, 50, 100}, {}, 1};
	again.replacement = 3;
	const ProjectileState s = fly(MISSILE, false, 60, again);
	KT1_CHECK(again.callbacks.empty() && again.asks == 1 && s.flights.at(10).unit == 3 && !s.flights.at(10).lost);
	Field ending;   // its own time would run out first: the 0.5 s replaces it
	ending.ttl = 4;
	fly(MISSILE, false, 6, ending);
	KT1_CHECK(ending.ttl == 16);
}

KT1_CASE("PRJ-LOST-OWN-RULES", "a ground aim never expires; a split torpedo's child asks and expires, but only in the water; a shot with no such life flies on; a new aim cancels the end") {
	const auto run = [&testCase](int32_t def, float y, bool splits, int32_t life, bool aimAgain, Field& w) {
		ProjectileState s = Make();
		s.specs[def].lostInWater = splits;
		s.specs[def].lostLife = life;
		w.units[2] = {{4000, y, 0}, {}, 1};
		w.shots[10] = {{0, y, 0}, {4, 0, 0}, {2, {}}};
		s.Created(10, 1, def, 1, w);
		w.units[2].dead = true;
		for (int32_t k = 2; k <= 60; ++k) {
			if (aimAgain && k == 10) ReplaceTarget(s.flights.at(10), {NONE, V3{4000, -40, 0}});
			s.GameFrame(k, w);
			if (k == 19) KT1_CHECK(w.callbacks.empty());   // lost at 2, asks at 5
		}
	};
	Field ground, split, falling, own, aimed;
	run(POINT, -40, false, 15, false, ground);
	KT1_CHECK(ground.callbacks.empty() && ground.asks == 0);
	run(MISSILE, -40, true, 15, false, split);
	KT1_CHECK(split.callbacks.size() == 1 && split.asks == 1);
	run(MISSILE, 50, true, 15, false, falling);
	KT1_CHECK(falling.callbacks.empty() && falling.asks == 0);
	run(TORPEDO, -40, false, 0, false, own);
	KT1_CHECK(own.callbacks.empty() && own.asks == 0);
	run(TORPEDO, -40, false, 15, true, aimed);
	KT1_CHECK(aimed.callbacks.empty() && aimed.asks == 1);
}

KT1_CASE("PRJ-LOST-LIFE", "DS-000247: a dropped torpedo has no end at the loss of its target, and none is 0 steps, not 1; other tracking shots get 0.5 s or their own time") {
	LostRule r;
	KT1_CHECK(LostLifeSteps(r, 30) == 0);            // it does not steer at a unit
	r.tracks = true;
	KT1_CHECK(LostLifeSteps(r, 30) == 15);
	r.named = 2;
	KT1_CHECK(LostLifeSteps(r, 30) == 60);
	r.named = -1;
	r.waterDrop = true;
	KT1_CHECK(LostLifeSteps(r, 30) == 0);
	r.splits = true;                                 // its children track
	KT1_CHECK(LostLifeSteps(r, 30) == 15);
	r.ownCountdown = true;
	KT1_CHECK(LostLifeSteps(r, 30) == 0);
	r.ownCountdown = false; r.stops = true;
	KT1_CHECK(LostLifeSteps(r, 30) == 0);

	LostRule dropped;
	dropped.tracks = dropped.waterDrop = true;
	ProjectileState s = Make();
	s.specs[TORPEDO].lostLife = LostLifeSteps(dropped, 30);
	Field w;
	w.units[2] = {{4000, -40, 0}, {}, 1};
	w.shots[10] = {{0, -40, 0}, {4, 0, 0}, {2, {}}};
	s.Created(10, 1, TORPEDO, 1, w);
	w.units[2].dead = true;
	for (int32_t k = 2; k <= 60; ++k) s.GameFrame(k, w);
	KT1_CHECK(w.callbacks.empty() && w.asks == 0 && s.flights.at(10).lost);
}

KT1_CASE("PRJ-LOST-SLOWS", "a shot that slows once its target is gone brakes to a stop on its heading, asks nothing and has no 0.5 s end; a new aim starts it again") {
	const auto fly = [&testCase](int32_t from, int32_t to, bool save, ProjectileState& s, Field& w) {
		for (int32_t k = from; k <= to; ++k) {
			if (save && k == 6) {
				ProjectileState o = Make();
				o.specs = s.specs;
				KT1_CHECK(Loads(Bytes(s), o));
				s = o;
			}
			s.GameFrame(k, w);
		}
	};
	for (const bool save : {false, true}) {
		ProjectileState s = Make();
		Spec& t = s.specs[MISSILE];
		t.zig = 0; t.lostLife = 0; t.lostTop = 2; t.lostAccel = 0.1f; t.lostStop = 10;
		Field w;
		w.units[2] = {{4000, 50, 0}, {}, 1};
		w.shots[10] = {{0, 50, 0}, {4, 0, 0}, {2, {}}};
		s.Created(10, 1, MISSILE, 1, w);
		fly(1, 1, save, s, w);
		KT1_CHECK(!s.Slowing(10) && w.shots[10].vel.x == 4);
		w.units[2].dead = true;
		fly(2, 2, save, s, w);                // held to its new top at once, and already braking
		KT1_CHECK(s.Slowing(10) && Near(w.shots[10].vel.x, 1.9f, 1e-4f));
		s.UnitGone(2);
		fly(3, 11, save, s, w);
		KT1_CHECK(Near(w.shots[10].vel.x, 1.0f, 1e-4f));
		fly(12, 60, save, s, w);              // 10 steps after the loss it stops, whatever speed is left
		const V3 v = w.shots[10].vel;
		KT1_CHECK(v.x == 0 && v.y == 0 && v.z == 0);
		KT1_CHECK(s.Slowing(10) && w.asks == 0 && w.callbacks.empty());
		KT1_CHECK(s.flights.at(10).dir && s.flights.at(10).dir->x == 1);
		ReplaceTarget(s.flights.at(10), {NONE, V3{4000, 50, 0}});
		s.GameFrame(61, w);
		KT1_CHECK(!s.Slowing(10) && w.shots[10].vel.x > 3.9f);
	}
}

KT1_CASE("PRJ-SELF-DESTRUCT", "a shot with its own countdown explodes where it is that long after its creation, steered or not, and lives until then") {
	for (const bool steered : {false, true}) {
		ProjectileState s = Make();
		s.specs[MISSILE].steer = steered;
		s.specs[MISSILE].selfDestruct = 20;
		Field w;
		w.ttl = 5;
		w.units[2] = {{4000, 50, 0}, {}, 1};
		w.shots[10] = {{0, 50, 0}, {4, 0, 0}, {2, {}}};
		s.Created(10, 1, MISSILE, 3, w);
		KT1_CHECK(w.ttl == 21);
		for (int32_t k = 3; k <= 22; ++k) s.GameFrame(k, w);
		KT1_CHECK(w.callbacks.empty());
		for (int32_t k = 23; k <= 40; ++k) s.GameFrame(k, w);
		KT1_CHECK(w.callbacks == std::vector<int32_t>{10});
	}
}

KT1_CASE("PRJ-LOFT-LAST-PLACE", "a lofted missile whose target dies goes on to where the target last was: no question, no 0.5 s end") {
	for (const bool removed : {false, true}) {   // the unit is dying, or it left the game before the missile's next step
		ProjectileState s = Make();
		s.specs[MISSILE].zig = 0;
		s.specs[MISSILE].loft = true;
		Field w;
		w.units[2] = {{400, 50, 0}, {}, 1};
		w.shots[10] = {{0, 50, 0}, {4, 0, 0}, {2, {}}};
		s.Created(10, 1, MISSILE, 1, w);
		w.units[2].pos = {400, 50, 80};       // it moved on after the launch
		s.GameFrame(2, w);
		if (removed) { s.UnitGone(2); w.units.erase(2); }
		else w.units[2].dead = true;
		ProjectileState o = Make();
		o.specs = s.specs;
		KT1_CHECK(Loads(Bytes(s), o));
		for (int32_t k = 3; k <= 60; ++k) o.GameFrame(k, w);
		const Flight& f = o.flights.at(10);
		KT1_CHECK(f.unit == NONE && !f.lost && f.aim && f.aim->x == 400 && f.aim->z == 80);
		KT1_CHECK(w.asks == 0 && w.callbacks.empty());
	}
}

KT1_CASE("PRJ-LOFT-KEEP", "a lofted missile of a one-pitch launcher leaves at its 65 degrees and still comes down on any target in range") {
	// T3-NAV-BATT-B-Y gun 2: 9 map units a second at launch, 2 more each second up to 30, at least 15 degrees of turn a second
	constexpr float MU = 8, SPS = 30, RAD = 3.14159265f / 180;
	const float c = std::cos(65 * RAD), sn = std::sin(65 * RAD);
	for (const float far : {80.0f, 120.0f, 200.0f}) {
		ProjectileState s = Make();
		Spec& m = s.specs[MISSILE];
		m.zig = 0;
		m.turn = 15 * RAD / SPS;
		m.speed = 9 * MU / SPS;
		m.accel = 2 * MU / (SPS * SPS);
		m.top = 30 * MU / SPS;
		m.range = 200 * MU;
		m.loft = true;
		m.keepLaunch = true;
		Field w;
		w.groundHeight = 0;
		w.units[2] = {{far * MU, 8, 0}, {}, 1};
		w.shots[10] = {{0, 24, 0}, {c * m.speed, sn * m.speed, 0}, {2, {}}};
		s.Created(10, 1, MISSILE, 0, w);
		KT1_CHECK(!s.flights.at(10).apex);
		KT1_CHECK(std::fabs(w.shots[10].vel.y - sn * m.speed) < 1e-5f);   // the launch is left as it was
		V3& p = w.shots[10].pos;
		float nearest = 1e9f;
		for (int32_t k = 1; k <= 60 * 30 && nearest > MU; ++k) {
			s.GameFrame(k, w);
			const V3 v = w.shots[10].vel;
			p = {p.x + v.x, p.y + v.y, p.z + v.z};
			nearest = std::min(nearest, std::sqrt((p.x - far * MU) * (p.x - far * MU) + (p.y - 8) * (p.y - 8) + p.z * p.z));
		}
		KT1_CHECK(nearest <= MU);
	}
}

KT1_CASE("PRJ-ONE-PITCH", "a missile that leaves a 65 degree launcher climbs, turns over at its own rate and comes down on its target") {
	// T3-NAV-BATT-B-Y gun 1: 5 map units a second at launch, 2 more each second up to 30, 15 degrees of turn a second
	constexpr float MU = 8, SPS = 30, RAD = 3.14159265f / 180;
	for (const float far : {80.0f, 120.0f, 200.0f}) {
		ProjectileState s = Make();
		Spec& m = s.specs[MISSILE];
		m.zig = 0;
		m.turn = 15 * RAD / SPS;
		m.speed = 5 * MU / SPS;
		m.accel = 2 * MU / (SPS * SPS);
		m.top = 30 * MU / SPS;
		m.range = 200 * MU;
		Field w;
		w.groundHeight = 0;
		w.units[2] = {{far * MU, 8, 0}, {}, 1};
		const auto up = KT1::Core::Ballistics::AtPitch({1, 0, 0}, std::cos(65 * RAD), std::sin(65 * RAD));
		w.shots[10] = {{0, 24, 0}, {up.x * m.top, up.y * m.top, up.z * m.top}, {2, {}}};
		s.Created(10, 1, MISSILE, 0, w);
		V3& p = w.shots[10].pos;
		float nearest = 1e9f, top = 0;
		for (int32_t k = 1; k <= 60 * 30 && nearest > MU; ++k) {
			s.GameFrame(k, w);
			const V3 v = w.shots[10].vel;
			if (k == 1) KT1_CHECK(v.y > 0.9f * std::sqrt(v.x * v.x + v.y * v.y));   // the steering keeps the launch direction
			p = {p.x + v.x, p.y + v.y, p.z + v.z};
			top = std::max(top, p.y);
			nearest = std::min(nearest, std::sqrt((p.x - far * MU) * (p.x - far * MU) + (p.y - 8) * (p.y - 8) + p.z * p.z));
		}
		KT1_CHECK(nearest <= MU);
		KT1_CHECK(top > 10 * MU && top < 40 * MU);
	}
}

KT1_CASE("PRJ-ZIG-DATA", "zigzag 1.05 mu every 0.42 s: three signed draws, held for 13 steps, then re-rolled") {
	ProjectileState s = Make();
	s.specs[MISSILE].zig = 8.4f;
	s.specs[MISSILE].zigEvery = 13;
	Field w;
	w.units[2] = {{400, 50, 0}, {0, 0, 0}, 1};
	w.shots[10] = {{0, 50, 0}, {4, 0, 0}, {2, {}}};
	w.draws = {1.0f, 0.0f, 0.5f, 0.5f, 0.5f, 0.5f};
	s.Created(10, 1, MISSILE, 1, w);
	s.GameFrame(1, w);
	KT1_CHECK(w.drawn == 3 && std::fabs(s.flights[10].off.x - 8.4f) < 1e-5f && std::fabs(s.flights[10].off.y + 8.4f) < 1e-5f && s.flights[10].off.z == 0);
	KT1_CHECK(*s.flights[10].nextZig == 14 && s.flights[10].offsets == 1);
	for (int32_t step = 2; step <= 13; ++step) s.GameFrame(step, w);
	KT1_CHECK(w.drawn == 3);
	s.GameFrame(14, w);
	KT1_CHECK(w.drawn == 6 && *s.flights[10].nextZig == 27 && s.flights[10].offsets == 2);
}

KT1_CASE("PRJ-ZIG-OFF", "zigzag with no interval: no draws and no offset, however large the amplitude") {
	ProjectileState s = Make();
	s.specs[MISSILE].zig = 8.4f;
	s.specs[MISSILE].zigEvery = 0;
	Field w;
	w.units[2] = {{400, 50, 0}, {0, 0, 0}, 1};
	w.shots[10] = {{0, 50, 0}, {4, 0, 0}, {2, {}}};
	w.draws = {1.0f, 0.0f, 0.5f};
	s.Created(10, 1, MISSILE, 1, w);
	s.GameFrame(1, w);
	s.GameFrame(2, w);
	s.GameFrame(3, w);
	KT1_CHECK(w.drawn == 0 && s.flights[10].off.x == 0 && s.flights[10].off.y == 0 && s.flights[10].off.z == 0);
	KT1_CHECK(s.flights[10].offsets == 0 && !s.flights[10].nextZig && s.flights[10].lastOff.x == 0 && s.flights[10].lastOff.y == 0 && s.flights[10].lastOff.z == 0);
}

KT1_CASE("PRJ-ZIG-TAPER", "zigzag halved at half the amplitude from the aim point: the effective offset tapers to nothing at the aim") {
	ProjectileState s = Make();
	s.specs[MISSILE].zig = 8.4f;
	s.specs[MISSILE].zigEvery = 13;
	Field w;
	w.units[2] = {{4.2f, 50, 0}, {0, 0, 0}, 1};
	w.shots[10] = {{0, 50, 0}, {4, 0, 0}, {2, {}}};
	w.draws = {1.0f, 0.0f, 0.5f};
	s.Created(10, 1, MISSILE, 1, w);
	s.GameFrame(1, w);
	KT1_CHECK(w.drawn == 3 && std::fabs(s.flights[10].off.x - 8.4f) < 1e-5f && std::fabs(s.flights[10].off.y + 8.4f) < 1e-5f && s.flights[10].off.z == 0);
	KT1_CHECK(std::fabs(s.flights[10].lastOff.x - 0.525f) < 1e-5f && std::fabs(s.flights[10].lastOff.y + 0.525f) < 1e-5f && s.flights[10].lastOff.z == 0);
}

KT1_CASE("PRJ-SHELL", "CMB-014 v4 R1, R2: the weapon's speed on the higher arc, nothing drawn, the shell gravity set and the rest made up each step") {
	ProjectileState s = Make();
	Field w;
	w.units[2] = {{100, 0, 0}, {0, 0, 0}, 1};   // the reach is 4 * 4 / 0.1 = 160
	w.shots[10] = {{0, 0, 0}, {0, 0, 4}, {2, {}}};
	const ShellLog l = s.Created(10, 1, SHELL, 1, w);
	const V3 v = w.shots[10].vel;
	KT1_CHECK(l.made && l.v == 4 && l.R == 100 && l.aimX == 100 && l.aimZ == 0 && w.drawn == 0);
	KT1_CHECK(std::fabs(std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z) - 4) < 1e-4f && v.y > v.x && v.x > 0 && v.z == 0);
	KT1_CHECK(std::fabs(v.x * (2 * v.y / 0.1f) - 100) < 0.05f);   // back at launch height 100 away
	KT1_CHECK(w.shots[10].gravity == -0.1f && std::fabs(s.flights[10].extraG + 0.15f) < 1e-6f);
	s.GameFrame(2, w);
	KT1_CHECK(std::fabs(w.shots[10].vel.y - v.y - 0.15f) < 1e-5f && *s.flights[10].peak == 0);
}

KT1_CASE("PRJ-SHELL-FALL", "PARITY:faf-re projectile/Projectile.cpp:900-903: a high shell stays on the parabola its aim solved, the gravity made up included: it passes through the point") {
	ProjectileState s = Make();
	Field w;
	w.shots[10] = {{0, 50, 0}, {4, 0, 0}, {NONE, V3{120, 50, 0}}};
	KT1_CHECK(s.Created(10, 1, SHELL, 1, w).made);
	V3 last;
	S& shot = w.shots[10];
	for (int32_t k = 2; k <= 400 && shot.pos.x < 120; ++k) {
		last = shot.pos;
		s.GameFrame(k, w);
		w.StepShotVelocity(10, {shot.vel.x, shot.vel.y - s.specs[SHELL].gravity, shot.vel.z}, NO_CEILING);   // CProjectile::Update
		w.Move(10);
	}
	KT1_CHECK(shot.pos.x >= 120);
	const float share = (120 - last.x) / (shot.pos.x - last.x);
	KT1_CHECK(Near(last.y + (shot.pos.y - last.y) * share, 50, 0.1f));
}

KT1_CASE("PRJ-SHELL-OUT", "CMB-014 v4 R2, case K: out of reach there is no arc: nothing is drawn and the shot keeps its launch") {
	ProjectileState s = Make();
	s.specs[SHELL].randomness = 1;
	s.specs[SHELL].speedRandom = 0.1f;
	Field w;
	w.units[2] = {{400, 0, 0}, {0, 0, 0}, 1};
	w.shots[10] = {{0, 0, 0}, {0, 0, 4}, {2, {}}};
	KT1_CHECK(!s.Created(10, 1, SHELL, 1, w).made && w.drawn == 0);
	KT1_CHECK(w.shots[10].vel.x == 0 && w.shots[10].vel.y == 0 && w.shots[10].vel.z == 4 && w.shots[10].gravity == 0);
	KT1_CHECK(s.flights[10].extraG == 0);
}

KT1_CASE("PRJ-SHELL-SPEED", "PARITY:BAL-MV: the launch speed takes one normal draw, then falls inside the reduce distance") {
	ProjectileState s = Make();
	s.specs[SHELL].reduceDist = 400;
	Field w;
	w.units[2] = {{100, 0, 0}, {0, 0, 0}, 1};
	w.shots[10] = {{0, 0, 0}, {0, 0, 4}, {2, {}}};
	KT1_CHECK(!s.Created(10, 1, SHELL, 1, w).made);   // half the speed reaches 40
	s.specs[SHELL].speed = 10;
	const ShellLog half = s.Created(10, 1, SHELL, 1, w);
	KT1_CHECK(half.made && std::fabs(half.v - 5) < 1e-5f && w.drawn == 0);
	s.specs[SHELL].speedRandom = 0.5f;
	w.draws = {0.75f, 0.5f};
	const float n = std::sqrt(-2 * std::log(0.25f) / 0.25f) * 0.5f;   // the polar method on (0.5, 0)
	const ShellLog drawn = s.Created(10, 1, SHELL, 1, w);
	KT1_CHECK(drawn.made && w.drawn == 2 && std::fabs(drawn.v - (10 + n * 0.5f) / 2) < 1e-4f);
}

KT1_CASE("PRJ-LOW-SPEED", "PARITY:BAL-MV, N36: a low shell whose own launch speed differs keeps it, on the angle solved with the weapon's speed") {
	ProjectileState s = Make();
	Spec low;
	low.low = low.lead = true; low.speed = 4; low.gravity = 0.1f;
	s.specs[DIRECT] = low;
	const auto fire = [&](float speed, float deviation) {
		s.specs[DIRECT].speedRandom = deviation;
		Field w;
		w.units[2] = {{100, 0, 0}, {0, 0, 0.5f}, 1};
		w.shots[10] = {{0, 0, 0}, {speed, 0, 0}, {2, {}}};
		s.Created(10, 1, DIRECT, 1, w);
		KT1_CHECK(w.drawn == 0);   // CCannon draws it, not this rule
		return w.shots[10].vel;
	};
	const auto pitch = [](const V3& v) { return std::atan2(v.y, std::sqrt(v.x * v.x + v.z * v.z)); };
	const auto length = [](const V3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); };
	const V3 plain = fire(4, 0), same = fire(4, 0.2f), fast = fire(4.4f, 0.2f);
	KT1_CHECK(plain.z > 0 && same.x == plain.x && same.y == plain.y && same.z == plain.z);   // no error drawn: the same launch
	KT1_CHECK(std::fabs(length(fast) - 4.4f) < 1e-4f && std::fabs(pitch(fast) - pitch(plain)) < 1e-5f);
	KT1_CHECK(std::fabs(fast.z / fast.x - plain.z / plain.x) < 1e-5f);
	const auto reach = [](const V3& v) { return 2 * v.y / 0.1f * std::sqrt(v.x * v.x + v.z * v.z); };
	KT1_CHECK(std::fabs(reach(fast) / reach(plain) - 1.21f) < 1e-3f);   // long, by the square of the speed
	// the draw: one pair, nothing drawn without a deviation
	int asked = 0;
	const auto half = [&asked] { return ++asked % 2 ? 0.75f : 0.5f; };
	KT1_CHECK(DrawSpeed(s.trig, 4, 0, half) == 4 && asked == 0);
	KT1_CHECK(std::fabs(DrawSpeed(s.trig, 4, 0.5f, half) - (4 + std::sqrt(-2 * std::log(0.25f) / 0.25f) * 0.25f)) < 1e-5f && asked == 2);
}

KT1_CASE("PRJ-SHELL-MOVING", "PARITY:BAL-LEAD: a moving unit is led unless the weapon does not lead") {
	ProjectileState s = Make();
	Field w;
	w.units[2] = {{100, 0, 0}, {0, 0, 0.5f}, 1};
	w.shots[10] = {{0, 0, 0}, {0, 0, 4}, {2, {}}};
	const ShellLog led = s.Created(10, 1, SHELL, 1, w);
	const V3 v = w.shots[10].vel;
	const float steps = 2 * v.y / 0.1f;
	KT1_CHECK(led.made && led.aimX == 100 && std::fabs(led.aimZ - 0.5f * steps) < 2 && std::fabs(v.z * steps - led.aimZ) < 0.1f);
	s.specs[SHELL].lead = false;
	KT1_CHECK(s.Created(10, 1, SHELL, 1, w).aimZ == 0);
}

KT1_CASE("PRJ-HIGH-JITTER", "DS-000166, PARITY:BAL-FR: firing randomness turns a high shell's launch by two normal draws, pitch then heading, in the shell's own frame; the speed is kept") {
	ProjectileState s = Make();
	Field w;
	w.units[2] = {{100, 0, 0}, {0, 0, 0}, 1};
	const auto fire = [&](float randomness, std::vector<float> draws) {
		s.specs[SHELL].randomness = randomness;
		w.shots[10] = {{0, 0, 0}, {0, 0, 4}, {2, {}}};
		w.draws = std::move(draws);
		w.drawn = 0;
		const ShellLog l = s.Created(10, 1, SHELL, 1, w);
		KT1_CHECK(l.made && l.aimX == 100 && l.aimZ == 0);
		return w.shots[10].vel;
	};
	const V3 exact = fire(0, {});
	KT1_CHECK(w.drawn == 0 && exact.z == 0);
	const float speed = std::sqrt(exact.x * exact.x + exact.y * exact.y);
	const float sigma = 2 * 3.14159265f / 180;
	const float n = std::sqrt(-2 * std::log(0.25f) / 0.25f) * 0.5f;   // the polar method on (0.5, 0)
	// the first pair lies outside the unit circle and is redrawn; pitch only: the elevation rises, the heading stays
	const V3 up = fire(2, {1.0f, 1.0f, 0.75f, 0.5f});
	KT1_CHECK(w.drawn == 4 && std::fabs(std::atan2(up.y, up.x) - (std::atan2(exact.y, exact.x) + n * sigma)) < 1e-4f && std::fabs(up.z) < 1e-4f);
	// heading only: the angle at the shell is n sigma, whatever its elevation
	const V3 side = fire(2, {0.5f, 0.75f});
	KT1_CHECK(w.drawn == 2 && std::fabs(std::fabs(side.z) / speed - std::sin(n * sigma)) < 1e-4f);
	KT1_CHECK(std::fabs(side.y / side.x - exact.y / exact.x) < 1e-3f);
	for (const V3& v : {up, side}) KT1_CHECK(std::fabs(std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z) - speed) < 1e-3f);
}

KT1_CASE("PRJ-HIGH-FIXED-SPREAD", "CO13: a high shell with a fixed spread radius takes its angle from the distance: twice as far away it is half as wide, and the radius wins over the weapon's own randomness") {
	ProjectileState s = Make();
	Field w;
	const float n = std::sqrt(-2 * std::log(0.25f) / 0.25f) * 0.5f;   // the polar method on (0.5, 0)
	const auto heading = [&](float distance, float radius, float randomness) {   // degrees off the aim, one heading draw
		s.specs[SHELL].fixedSpread = radius;
		s.specs[SHELL].randomness = randomness;
		w.units[2] = {{distance, 0, 0}, {0, 0, 0}, 1};
		w.shots[10] = {{0, 0, 0}, {0, 0, 4}, {2, {}}};
		w.draws = {0.5f, 0.75f};
		w.drawn = 0;
		const ShellLog l = s.Created(10, 1, SHELL, 1, w);
		KT1_CHECK(l.made && l.R == distance);
		const V3 v = w.shots[10].vel;
		return std::asin(std::fabs(v.z) / std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z)) * 180 / 3.14159265f;
	};
	KT1_CHECK(std::fabs(heading(120, 10, 0) - n) < 1e-3f && w.drawn == 2);        // 12 x 10 / 120: one degree
	KT1_CHECK(std::fabs(heading(60, 10, 0) - 2 * n) < 1e-3f && w.drawn == 2);
	KT1_CHECK(std::fabs(heading(120, 10, 3) - n) < 1e-3f && w.drawn == 2);        // not three degrees
	KT1_CHECK(std::fabs(heading(120, 0, 3) - 3 * n) < 1e-3f && w.drawn == 2);     // no radius: the weapon's own
	KT1_CHECK(heading(120, 0, 0) == 0 && w.drawn == 0);
	// a target on the move: the distance is to where it is, not to the aim point ahead of it
	w.units[2] = {{120, 0, 0}, {0.2f, 0, 0}, 1};
	s.specs[SHELL].fixedSpread = 10;
	w.shots[10] = {{0, 0, 0}, {0, 0, 4}, {2, {}}};
	w.draws = {0.5f, 0.75f};
	w.drawn = 0;
	KT1_CHECK(s.Created(10, 1, SHELL, 1, w).R > 121);
	const V3 v = w.shots[10].vel;
	KT1_CHECK(std::fabs(std::asin(std::fabs(v.z) / std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z)) * 180 / 3.14159265f - n) < 1e-3f);
}

KT1_CASE("PRJ-HIGH-JITTER-SIGMA", "DS-000166: over many shells the error on each axis has mean 0 and a standard deviation of firing_randomness degrees") {
	ProjectileState s = Make();
	s.specs[SHELL].randomness = 1.35f;
	Field w;
	w.units[2] = {{0, 0, 100}, {0, 0, 0}, 1};
	constexpr int N = 4000;
	uint32_t seed = 1;
	for (int i = 0; i < 4 * N; ++i) {   // a fixed generator, so the case gives the same result every run
		seed = seed * 1664525u + 1013904223u;
		w.draws.push_back(static_cast<float>(seed >> 8) / 16777216.0f);
	}
	const double exact = 0.5 * (3.14159265 - std::asin(0.1 * 100 / (4.0 * 4.0)));   // the higher of the two arcs
	double sp = 0, sh = 0, pp = 0, hh = 0, ph = 0;
	for (int i = 0; i < N; ++i) {
		w.shots[10] = {{0, 0, 0}, {0, 0, 4}, {2, {}}};
		s.Created(10, 1, SHELL, 1, w);
		const V3 v = w.shots[10].vel;
		const double speed = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
		const double h = std::asin(v.x / speed) * 180 / 3.14159265, p = (std::atan2(v.y, v.z) - exact) * 180 / 3.14159265;
		sp += p; sh += h; pp += p * p; hh += h * h; ph += p * h;
	}
	KT1_CHECK(w.drawn < w.draws.size());
	KT1_CHECK(std::fabs(sp / N) < 0.1 && std::fabs(sh / N) < 0.1);
	KT1_CHECK(std::fabs(std::sqrt(pp / N) - 1.35) < 0.08 && std::fabs(std::sqrt(hh / N) - 1.35) < 0.08);
	KT1_CHECK(std::fabs(ph / N) < 0.12);
}

KT1_CASE("PRJ-POINT-TORP", "CMB-005 v3 R6: one ground point from three draws; CMB-022 v2 R8: straight to the water, then the entry stop") {
	ProjectileState s = Make();
	Field w;
	w.units[2] = {{400, 5, 0}, {1, 0, 0}, 1};
	w.shots[10] = {{0, 50, 0}, {0, 0, 4}, {2, {}}};
	w.draws = {1.0f, 0.5f, 0.0f};
	s.Created(10, 1, POINT, 1, w);
	KT1_CHECK(s.flights[10].unit == NONE && s.flights[10].aim->x == 410 && s.flights[10].aim->y == 11 && s.flights[10].aim->z == -20);
	w.shots[11] = {{0, 20, 0}, {3, -4, 0}, {2, {}}};
	s.Created(11, 1, TORPEDO, 1, w);
	s.GameFrame(2, w);
	KT1_CHECK(w.shots[11].vel.y == -4 && !s.flights[11].wet);
	w.shots[11].pos.y = -2;
	s.GameFrame(3, w);
	KT1_CHECK(s.flights[11].wet && s.flights[11].airSpeed == 5 && s.flights[11].dirOwn);
	s.GameFrame(6, w);   // one tick into a stop of two: half the air speed
	const V3 v = w.shots[11].vel;
	KT1_CHECK(std::fabs(std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z) - 2.5f) < 1e-4f);
}

KT1_CASE("PRJ-GROUND-SNAPSHOT", "port 07-021: a unit ground point is a snapshot at launch; the unit moving after does not move the aim") {
	ProjectileState s = Make();
	Field w;
	w.units[2] = {{400, 0, 0}, {1, 0, 0}, 1};   // moving
	w.units[2].sx = 20; w.units[2].sy = 12; w.units[2].sz = 40; w.units[2].cy = 0; w.units[2].cz = 0; w.units[2].heading = 0;
	w.shots[10] = {{0, 50, 0}, {0, 0, 4}, {2, {}}};
	w.draws = {1.0f, 1.0f, 0.0f};
	s.Created(10, 1, POINT, 1, w);
	KT1_CHECK(w.drawn == 3 && s.flights[10].unit == NONE && s.flights[10].aim->x == 410 && s.flights[10].aim->y == 12 && s.flights[10].aim->z == -20);
	const V3 aim = *s.flights[10].aim;
	const V3 point = *s.flights[10].point;
	w.units[2].pos = {4000, 0, 4000};
	s.GameFrame(2, w);
	s.GameFrame(3, w);
	const Flight& f = s.flights[10];
	KT1_CHECK(f.unit == NONE && !f.lost && f.aim->x == aim.x && f.aim->y == aim.y && f.aim->z == aim.z);
	KT1_CHECK(f.point->x == point.x && f.point->y == point.y && f.point->z == point.z);
}

KT1_CASE("PRJ-GROUND-OFFSET-HEADING", "port 07-021: the offset widens the box, a negative Y offset is clamped and the point turns with the heading") {
	ProjectileState s = Make();
	s.specs[POINT].groundMargin = 0.325f;   // 2.6 elmos at 8 elmos a map unit; the spread is already 1
	Field w;
	w.units[2] = {{400, 10, 0}, {0, 0, 0}, 1};
	w.units[2].sy = 12; w.units[2].cy = -4;   // clamped: sy 8, cy 0
	w.units[2].heading = 16384;   // a quarter turn
	w.shots[10] = {{0, 50, 0}, {0, 0, 4}, {2, {}}};
	w.draws = {1.0f, 0.5f, 0.5f};
	s.Created(10, 1, POINT, 1, w);
	KT1_CHECK(w.drawn == 3 && std::fabs(s.flights[10].aim->x - 400) < 1e-4f && s.flights[10].aim->y == 14 && std::fabs(s.flights[10].aim->z + 11.3f) < 1e-4f);
}

KT1_CASE("PRJ-GROUND-BOX-CENTRE", "a box known by its centre: every ground point lies between the origin or the bottom and the top") {
	struct Box { float centre, height, low, mid, high; };
	// the T3 battleship afloat (L24409), a box on the ground, a raised one, and one wholly below its origin (the original's own rule: half of its top)
	for (const Box& b : {Box{3.0f, 28.8f, 0, 8.7f, 17.4f}, Box{6, 12, 0, 6, 12}, Box{16, 12, 10, 16, 22}, Box{-20, 12, -14, -7, 0}}) {
		for (const float draw : {0.0f, 0.5f, 1.0f}) {
			ProjectileState s = Make();
			Field w;
			w.units[2] = {{400, 0, 0}, {0, 0, 0}, 1};
			w.units[2].sy = b.height; w.units[2].cy = BoxBottom(b.centre, b.height);
			w.shots[10] = {{0, 50, 0}, {0, 0, 4}, {2, {}}};
			w.draws = {0.5f, draw, 0.5f};
			s.Created(10, 1, POINT, 1, w);
			const float y = s.flights[10].aim->y;
			KT1_CHECK(y >= b.low - 1e-3f && y <= b.high + 1e-3f && (draw != 0.5f || std::fabs(y - b.mid) < 1e-3f));
		}
	}
}

KT1_CASE("PRJ-GROUND-POINT-GROUND", "port 07-021: a ground aim is jittered in X and Z and put on the surface at the jittered place") {
	ProjectileState s = Make();
	s.specs[POINT].groundSpread = 0.52f;
	s.specs[POINT].groundMargin = 0.325f;
	Field w;
	w.groundHeight = 4;
	w.shots[10] = {{0, 50, 0}, {0, 0, 4}, {NONE, V3{100, 7, 200}}};
	w.draws = {1.0f, 0.0f};
	s.Created(10, 1, POINT, 1, w);
	KT1_CHECK(w.drawn == 2 && s.flights[10].unit == NONE && std::fabs(s.flights[10].aim->x - 100.936f) < 1e-4f && s.flights[10].aim->y == 4 && std::fabs(s.flights[10].aim->z - 199.064f) < 1e-4f);
}

KT1_CASE("PRJ-GROUND-POINT-WATER", "a ground aim over water is on its face for a shot that ends there, on the bed for one that dives; the draws are the same") {
	for (const float bed : {-80.0f, 4.0f}) {
		for (const bool face : {true, false}) {
			ProjectileState s = Make();
			s.specs[POINT].groundSpread = 0.52f;
			s.specs[POINT].groundMargin = 0.325f;
			s.specs[POINT].waterFace = face;
			Field w;
			w.groundHeight = bed;
			w.shots[10] = {{0, 50, 0}, {0, 0, 4}, {NONE, V3{100, 0, 200}}};
			w.draws = {1.0f, 0.0f};
			s.Created(10, 1, POINT, 1, w);
			const V3 a = *s.flights[10].aim;
			KT1_CHECK(w.drawn == 2 && std::fabs(a.x - 100.936f) < 1e-4f && std::fabs(a.z - 199.064f) < 1e-4f);
			KT1_CHECK(a.y == (face && bed < 0 ? 0.0f : bed));
		}
	}
}

KT1_CASE("PRJ-CALLBACK", "07-032/040: a callback that removes or replaces another pending object cancels its old event") {
	ProjectileState s = Make();
	s.specs[DIRECT].flight = s.specs[DIRECT].burst = true;
	s.specs[DIRECT].direct = false;
	Field w;
	w.callbackState = &s;
	for (int32_t id = 10; id <= 13; ++id) {
		w.shots[id] = {{0, 10, 0}, {}, {NONE, V3{0, 10, 0}}};
		s.Created(id, 1, DIRECT, 1, w);
	}
	s.GameFrame(2, w);
	KT1_CHECK(w.callbacks.size() == 2 && w.callbacks[0] == 10 && w.callbacks[1] == 13);
	KT1_CHECK(s.flights.at(12).created == 2 && s.flights.at(12).burstAt);
	s.GameFrame(3, w);
	s.GameFrame(4, w);
	KT1_CHECK(w.callbacks.size() == 3 && w.callbacks.back() == 12);
}

KT1_CASE("PRJ-SCRIPT-REFERENCE", "07-021/027: changing script references clears stale cached fields and survives a save") {
	ProjectileState s = Make();
	Flight& f = s.flights[10];
	f.def = POINT;
	f.aim = f.point = f.lastAim = V3{1, 2, 3};
	f.lastOff = {4, 5, 6};
	f.lost = true;
	ReplaceTarget(f, {3, {}});
	KT1_CHECK(f.unit == 3 && !f.lost && !f.aim && !f.point && !f.lastAim && f.lastOff.x == 0);
	ProjectileState restored = Make();
	KT1_CHECK(Loads(Bytes(s), restored));
	Flight& r = restored.flights.at(10);
	KT1_CHECK(r.unit == 3 && !r.lost && !r.aim && !r.point && !r.lastAim);
	r.lost = true;
	ReplaceTarget(r, {NONE, V3{7, 8, 9}});
	KT1_CHECK(r.unit == NONE && r.aim && r.aim->z == 9 && !r.point && !r.lost);
}

KT1_CASE("PRJ-SAVE", "flights, passes and flags come back; other defs and a cut chunk are refused") {
	ProjectileState s = Make();
	Field w;
	w.units[1] = {{0, 0, 0}, {}, 0};
	w.units[2] = {{400, 50, 0}, {0, 0, 0}, 1};
	w.units[3] = {{100, 0, 5}, {}, 1};
	w.shots[10] = {{0, 50, 0}, {0, 0, 4}, {2, {}}};
	w.shots[12] = {{0, 0, 0}, {5, 0, 0}, {2, {}}};
	s.Created(10, 1, MISSILE, 1, w);
	s.Created(12, 1, DIRECT, 1, w);
	s.flights[10].zig = 3.0f;
	s.GameFrame(1, w);
	s.passList[12].list = {3};   // a pass as an older save holds it (HIT-CORR makes none now)
	s.passes[3] = 1;
	const std::string bytes = Bytes(s);
	ProjectileState o = Make();
	KT1_CHECK(Loads(bytes, o) && Bytes(o) == bytes && o.flights.size() == 1 && o.passes.size() == 1 && o.pins.size() == 1);
	ProjectileState other = Make();
	other.specs[MISSILE].flight = false;
	other.pins[98] = 1;
	const std::string before = Bytes(other);
	KT1_CHECK(!Loads(bytes, other) && Bytes(other) == before);
	ProjectileState x = Make();
	x.flights[99].def = MISSILE;
	x.pins[98] = 1;
	x.origCollide[98] = true;
	const std::string live = Bytes(x);
	for (size_t cut = 0; cut < bytes.size(); ++cut) {
		KT1_CHECK(!Loads(bytes.substr(0, cut), x) && Bytes(x) == live);
	}
	KT1_CHECK(!Loads(bytes + "x", x) && Bytes(x) == live);
	KT1_CHECK(Loads(bytes, x) && Bytes(x) == bytes);
}

KT1_CASE("PRJ-TERM", "PARITY:BAL-ZIGZAG: a shot with no flight script keeps its whole weave and its own turn rate to the end; the draws come no sooner near its target") {
	float turned[2] = {};
	for (const bool near : {false, true}) {
		ProjectileState s = Make();
		s.specs[MISSILE].zig = 33.6f;   // 4.2 mu
		Field w;
		w.units[2] = {{400, 50, 0}, {0, 0, 0}, 1};
		w.shots[10] = {{0, 50, 0}, {0, 0, 4}, {2, {}}};
		w.draws = {1.0f, 0.5f, 0.5f, 1.0f, 0.5f, 0.5f};
		s.Created(10, 1, MISSILE, 1, w);
		s.GameFrame(1, w);
		if (near) w.shots[10].pos = {320, 50, 0};   // a fifth of the way left
		w.shots[10].vel = {0, 0, 4};
		s.GameFrame(2, w);
		turned[near] = w.shots[10].vel.x;
		KT1_CHECK(!s.flights[10].terminal && s.flights[10].offsets == 1 && s.flights[10].off.x == 33.6f);
		s.GameFrame(6, w);
		KT1_CHECK(s.flights[10].offsets == 2 && s.flights[10].off.x == 33.6f);
	}
	KT1_CHECK(std::fabs(turned[0] - turned[1]) < 1e-4f && std::fabs(turned[0] - 4 * std::sin(0.1f)) < 1e-4f);
}

KT1_CASE("PROJ-DS39-ACCEL-TTL", "DS-000039, PARITY:FAF ProjectileLifetime: a shot that starts slow and speeds up still lives long enough to cross its range") {
	Spec w;   // AA-X-like: 160 -> 200 elmos/s over a 256-elmo range, at 30 steps a second
	w.speed = 160.0f / 30; w.top = 200.0f / 30; w.accel = 0.01778f; w.range = 256;
	const int32_t stock = static_cast<int32_t>(std::floor(w.range / w.top)) - 1;   // LaserCannon: range / top - 1
	const int32_t need = AccelSteps(w.range, w.speed, w.accel, w.top);
	KT1_CHECK(need > stock);
	KT1_CHECK(SpedUpTtl(stock, w) > need);
	KT1_CHECK(SpedUpTtl(1000, w) == 1000);   // never shortened
	Spec flat = w; flat.accel = 0;
	KT1_CHECK(SpedUpTtl(stock, flat) == stock);   // a shot that does not speed up keeps its stock lifetime
	KT1_CHECK(AccelSteps(10, 0, 0, 0) == 0 && AccelSteps(0, 5, 1, 6) == 0);
	KT1_CHECK(AccelSteps(12, 2, 1, 4) == 4);   // by the mean of each step's two speeds 2.5 + 3.5 + 4 = 10, then 14
}

KT1_CASE("PRJ-GUIDED-LEAD", "DS-000165: a guided shot leads with two passes at top speed, and not at all when its projectile does not lead") {
	// the slope (z over x) of the first steered step at a target 300 elmos ahead; the shot turns onto its aim at once
	const auto slope = [](bool lead, float top, const V3& tvel) {
		ProjectileState s = Make();
		Spec& m = s.specs[MISSILE];
		m.zig = 0; m.turn = 3; m.speed = 4; m.top = top; m.guidedLead = lead;
		Field w;
		w.units[2] = {{300, 0, 0}, tvel, 1};
		w.shots[10] = {{0, 0, 0}, {4, 0, 0}, {2, {}}};
		s.Created(10, 1, MISSILE, 1, w);
		s.GameFrame(2, w);
		return w.shots[10].vel.z / w.shots[10].vel.x;
	};
	const V3 crossing{0, 0, 1}, still{0, 0, 0};
	// launched at 4 elmos a step, tops out at 5: 300 / 5 = 60 steps, then sqrt(300^2 + 60^2) / 5 = 61.188
	KT1_CHECK(std::fabs(slope(true, 5, crossing) - 61.188f / 300) < 1e-4f);
	// no speeding up, so its one speed is its top speed: 75 steps, then sqrt(300^2 + 75^2) / 4 = 77.308
	KT1_CHECK(std::fabs(slope(true, 0, crossing) - 77.308f / 300) < 1e-4f);
	KT1_CHECK(std::fabs(slope(false, 5, crossing)) < 1e-5f);   // straight at where the target is
	KT1_CHECK(std::fabs(slope(true, 5, still)) < 1e-5f);
}

KT1_CASE("PRJ-STAGES", "PARITY: a missile's script changes its top speed, acceleration and turn rate at set times after launch") {
	Spec read;
	ParseStages("0.4:2:-:-;1.0:60:18.5:-;1.4:-:-:360", 8, 30, read);
	KT1_CHECK_EQ(read.stageCount, 3);
	KT1_CHECK(read.stages[0].at == 12 && read.stages[1].at == 30 && read.stages[2].at == 42);
	KT1_CHECK(Near(read.stages[0].top, 2.0f * 8 / 30, 1e-5f) && read.stages[0].accel < 0 && read.stages[0].turn < 0);
	KT1_CHECK(Near(read.stages[1].accel, 18.5f * 8 / 900, 1e-5f) && Near(read.stages[2].turn, 2 * 3.14159265f / 30, 1e-5f));
	ParseStages("0:50:-:0", 8, 30, read);
	KT1_CHECK(read.stageCount == 1 && read.stages[0].at == 0 && read.stages[0].turn > 0 && read.stages[0].turn < 1e-5f);
	ParseStages(nullptr, 8, 30, read);
	KT1_CHECK_EQ(read.stageCount, 0);

	ProjectileState s = Make();
	Spec& m = s.specs[MISSILE];
	m.zig = 0; m.top = 8; m.accel = 1;
	m.stages = {Stage{3, 1, -1, -1}, Stage{6, 20, 2, -1}};
	m.stageCount = 2;
	Field w;
	w.units[2] = {{0, 50, 4000}, {0, 0, 0}, 1};
	w.shots[10] = {{0, 50, 0}, {0, 0, 4}, {2, {}}};
	s.Created(10, 1, MISSILE, 1, w);
	for (int32_t age = 1; age <= 8; ++age) {
		s.GameFrame(1 + age, w);
		const float want[] = {5, 6, 1, 1, 1, 3, 5, 7};
		KT1_CHECK(Near(w.shots[10].vel.z, want[age - 1], 1e-3f));
	}
}

KT1_CASE("PRJ-STAGE-DRAW", "PARITY: SetAcceleration(10 + Random() * 8): the acceleration a stage sets is each shot's own, drawn once as the stage starts, evenly from 6 to 14 for 10 and 4") {
	const auto fly = [&testCase](float random, std::vector<float> draws, size_t used) {
		ProjectileState s = Make();
		Spec& m = s.specs[MISSILE];
		m.zig = 0; m.top = 100; m.accel = 1;
		m.stages = {Stage{3, 1000, 10, -1}};
		m.stageCount = 1;
		m.stageAccelRandom = random;
		Field w;
		w.draws = std::move(draws);
		w.units[2] = {{0, 50, 400000}, {0, 0, 0}, 1};
		w.shots[10] = {{0, 50, 0}, {0, 0, 4}, {2, {}}};
		s.Created(10, 1, MISSILE, 1, w);
		for (int32_t age = 1; age <= 2; ++age) s.GameFrame(1 + age, w);
		KT1_CHECK(Near(w.shots[10].vel.z, 6, 1e-3f) && w.drawn == 0 && !s.flights.at(10).accel);   // before the stage: as every other
		for (int32_t age = 3; age <= 6; ++age) s.GameFrame(1 + age, w);
		KT1_CHECK_EQ(w.drawn, used);
		return w.shots[10].vel.z;
	};
	KT1_CHECK(Near(fly(0, {0, 0}, 0), 6 + 4 * 10, 1e-2f));
	KT1_CHECK(Near(fly(4, {0, 1}, 1), 6 + 4 * 6, 1e-2f));
	KT1_CHECK(Near(fly(4, {1, 0}, 1), 6 + 4 * 14, 1e-2f));
}

KT1_CASE("PRJ-LOFT-DRAW", "PARITY: HeightDistanceFactorRange: each lofted shot climbs to its own height, evenly to either side of the usual one; without a share all climb alike and nothing is drawn") {
	const auto top = [&testCase](float share, float draw) {
		ProjectileState s = Make();
		Spec& m = s.specs[MISSILE];
		m.zig = 0; m.loft = true; m.loftRandom = share;
		Field w;
		w.draws = {draw};
		w.units[2] = {{880, 50, 0}, {0, 0, 0}, 1};
		w.shots[10] = {{0, 50, 0}, {4, 0, 0}, {2, {}}};
		s.Created(10, 1, MISSILE, 1, w);
		KT1_CHECK_EQ(w.drawn, size_t{share > 0});
		KT1_CHECK(s.flights.at(10).apex.has_value());
		return s.flights.at(10).apex.value_or(V3{}).y - 50;
	};
	const float usual = top(0, 0);
	KT1_CHECK(usual > 0);
	KT1_CHECK(Near(top(0.1f, 0), usual * 0.9f, 1e-2f) && Near(top(0.1f, 1), usual * 1.1f, 1e-2f) && Near(top(0.1f, 0.5f), usual, 1e-2f));
}

KT1_RATE_CASE("PRJ-LOFT-TOP", "a lofted shot makes for its target within a tenth of a second of its arc's top, at any sim rate") {
	const int sps = testCase.StepsPerSecond();
	ProjectileState s = Make();
	s.values.stepsPerSecond = sps;
	Spec& m = s.specs[MISSILE];
	m.zig = 0; m.loft = true; m.speed = 120.0f / sps; m.turn = 3.0f / sps;
	Field w;
	w.units[2] = {{880, 50, 0}, {0, 0, 0}, 1};
	w.shots[10] = {{0, 50, 0}, {m.speed, 0, 0}, {2, {}}};
	s.Created(10, 1, MISSILE, 0, w);
	const std::optional<V3> top = s.flights.at(10).apex;
	KT1_CHECK(top.has_value());
	V3& p = w.shots[10].pos;
	float left = 1e9f;     // the way to go to the top, level, as the shot turns to its target
	for (int32_t step = 1; step <= 10 * sps && left > 1e8f; ++step) {
		s.GameFrame(step, w);
		if (!s.flights.at(10).apex) left = top->x - p.x;
		const V3 v = w.shots[10].vel;
		p = {p.x + v.x, p.y + v.y, p.z + v.z};
	}
	KT1_CHECK(left <= 12.01f && left > -12.01f);     // 120 elmos a second
}

KT1_RATE_CASE("PRJ-SHELL-BACK", "a high shell is not back at its launch height in its first two thirtieths of a second") {
	const int sps = testCase.StepsPerSecond();
	ProjectileState s = Make();
	s.values.stepsPerSecond = sps;
	Field w;
	w.units[2] = {{400, 50, 0}, {0, 0, 0}, 1};
	w.shots[10] = {{0, 50, 0}, {4, 0, 0}, {2, {}}};
	s.Created(10, 1, SHELL, 0, w);
	w.shots[10].pos.y = 40;
	int32_t back = 0;
	for (int32_t step = 1; step <= 5 && back == 0; ++step) {
		s.GameFrame(step, w);
		back = s.flights.at(10).backFrame.value_or(0);
	}
	KT1_CHECK_EQ(back, sps == 30 ? 3 : 2);
}

KT1_CASE("PRJ-OWN-ACCEL-SAVE", "a shot's own acceleration survives a save and it flies on as the unbroken one") {
	ProjectileState s = Make();
	Field w;
	s.specs[MISSILE].zig = 0;
	s.specs[MISSILE].accel = 0.05f;
	s.specs[MISSILE].top = 8;
	w.units[2] = {{4000, 50, 0}, {0, 0, 0}, 1};
	w.shots[10] = {{0, 50, 0}, {4, 0, 0}, {2, {}}};
	s.Created(10, 1, MISSILE, 1, w);
	s.flights[10].accel = 0.02f;
	const std::string bytes = Bytes(s);
	ProjectileState o = Make();
	o.specs = s.specs;
	KT1_CHECK(Loads(bytes, o) && o.flights[10].accel == s.flights[10].accel && Bytes(o) == bytes);
	Field v = w;
	for (int32_t f = 1; f <= 30; ++f) { s.GameFrame(f, w); o.GameFrame(f, v); }
	KT1_CHECK(w.shots[10].vel.x > 4.1f && w.shots[10].vel.x == v.shots[10].vel.x && Bytes(o) == Bytes(s));
}

namespace {
constexpr float FROM_LEVEL = 65;   // XAS0306 TurretPitch, degrees
// PARITY: AIFMissileSerpentine03 of XAS0306's front launcher: 5 map units a second here 15, +2 a second squared to 30; its script's numbers
void Serpentine(Spec& m, float mu, float rate, bool spread) {
	const float rad = 3.14159265f / 180;
	m = Spec{};
	m.flight = m.steer = m.loft = m.keepLaunch = m.ground = true;
	m.groundSpread = m.groundMargin = 0;
	m.speed = 15 * mu / rate; m.top = 30 * mu / rate; m.accel = 2 * mu / (rate * rate); m.turn = 15 * rad / rate;
	m.termMult = 1;
	m.climb.on = true;
	m.climb.ticks = {26, spread ? 10.0f : 0};
	m.climb.turn = {6 * rad / rate, spread ? 2 * rad / rate : 0};
	m.climb.ratio = {5, 0};
	m.climb.least = {10 * mu, 0};
	m.climb.angle = {45 * rad, 0};
}
struct Trip { float top = 0, topAt = 0; int32_t boost = 0, hit = 0; float miss = 1e9f; };
ProjectileState MakeAt(int32_t rate) {
	ProjectileState s = Make();
	s.values.stepsPerSecond = s.values.sweepSteps = rate;
	s.values.stepsPerTick = rate / 10;   // the original's ticks are 0.1 s
	return s;
}
// flies one to a point `far` map units away on level ground
Trip FlyScript(ProjectileState& s, Field& w, float far, float level = FROM_LEVEL) {
	const int32_t rate = s.values.stepsPerSecond;
	const float rad = 3.14159265f / 180, speed = s.specs[MISSILE].speed;
	w.groundHeight = 0;
	w.shots[10] = {{0, 0, 0}, {speed * std::cos(level * rad), speed * std::sin(level * rad), 0}, {NONE, V3{far * 8, 0, 0}}};
	s.Created(10, 1, MISSILE, 0, w);
	w.Move(10);   // the engine moves it in the step it is fired in: units fire after the rules and before the shots move
	Trip t;
	for (int32_t f = 1; f <= 40 * rate && t.hit == 0; ++f) {
		s.GameFrame(f, w);
		w.Move(10);
		const S& shot = w.shots[10];
		if (t.boost == 0 && s.flights.at(10).leg == Leg::Boost) t.boost = f;
		if (shot.pos.y / 8 > t.top) { t.top = shot.pos.y / 8; t.topAt = static_cast<float>(f) / rate; }
		t.miss = std::min(t.miss, std::hypot(shot.pos.x - far * 8, shot.pos.y) / 8);
		if (shot.pos.y <= 0) t.hit = f;
		if (w.ttl > 0 && --w.ttl == 0) break;   // its life is over
	}
	return t;
}
} // namespace

KT1_RATE_CASE("PRJ-CLIMB-PATH", "PARITY: XAS0306's missiles fly their script's launch, boost, glide and end: the same height and time as the launcher's path worked out in ticks (MissilePath.cpp), at either step rate") {
	const int32_t rate = testCase.StepsPerSecond();
	// it is seen at whole steps, so up to half a step from the point
	const float travel = 30.0f / static_cast<float>(rate);   // map units a step at its top speed
	for (const auto& [far, level] : {std::pair{90.0f, FROM_LEVEL}, {150.0f, FROM_LEVEL}, {200.0f, FROM_LEVEL}, {150.0f, 85.0f}, {150.0f, 75.0f}}) {   // the last two: a longer turn in the climb
		ProjectileState s = MakeAt(rate);
		Serpentine(s.specs[MISSILE], 8, rate, false);
		Field w;
		const Trip t = FlyScript(s, w, far, level);
		namespace SL = KT1::Core::Silo;
		SL::Missile m;
		SL::Def d;
		m.kind = 0;
		m.x = far * 8;
		d.flight.accel = 2; d.flight.top = 30; d.flight.start = 15; d.flight.angle = level;
		d.flight.launchTicks = 26; d.flight.launchTurn = 6; d.flight.heightFactor = 5; d.flight.minHeight = 10; d.flight.boostAngle = 45;
		const SL::Trig trig{[](float a) { return std::sin(a); }, [](float a) { return std::cos(a); }, [](float a, float b) { return std::atan2(a, b); }};
		KT1_CHECK(SL::Route(m, d, trig, rate, 8));
		const float top = *std::max_element(m.up.begin(), m.up.end()) / 8;
		KT1_CHECK(top > 20);
		// both move by the mean of the old and the new velocity (PARITY:faf-re projectile/Projectile.cpp:900-903). The move of the step it is
		// fired in has no gain in speed yet, so ours is slower by one step of it all the way up
		KT1_CHECK(Near(t.top, top, 4.0f / static_cast<float>(rate)));
		KT1_CHECK(t.hit > 0 && Near(static_cast<float>(t.hit), static_cast<float>(m.hitFrame), static_cast<float>(rate) / 10 + 1));
		KT1_CHECK(t.miss < 0.5f + travel / 2);
	}
}

KT1_RATE_CASE("PRJ-CLIMB-DRAW", "PARITY: LaunchTicks 26 +- 10, LaunchTurnRate 6 +- 2: each missile turns over at its own moment, 1.5 to 3.5 s after launch, whole ticks; with no range nothing is drawn") {
	const int32_t rate = testCase.StepsPerSecond(), tick = rate / 10;
	const auto fly = [&testCase, rate](bool spread, std::vector<float> draws, size_t used) {
		ProjectileState s = MakeAt(rate);
		Serpentine(s.specs[MISSILE], 8, rate, spread);
		Field w;
		w.draws = {0.5f, 0.5f};   // the ground point's own two
		w.draws.insert(w.draws.end(), draws.begin(), draws.end());
		const Trip t = FlyScript(s, w, 150);
		KT1_CHECK_EQ(w.drawn, 2 + used);
		return t;
	};
	KT1_CHECK_EQ(fly(false, {}, 0).boost, 25 * tick);
	const Trip early = fly(true, {0.5f, 0}, 2), mean = fly(true, {0.5f, 0.5f}, 2), late = fly(true, {0.5f, 0.9999f}, 2);
	KT1_CHECK(early.boost == 15 * tick && mean.boost == 25 * tick && late.boost == 35 * tick);
	KT1_CHECK(late.top > early.top + 2 && early.miss < 1 && late.miss < 1);
}

namespace {
// PARITY: SIFLaanseTacticalMissile01 of XSL0111: 4 map units a second, +14 a second squared to 28; its script's numbers without their spreads
void Laanse(Spec& m, float mu, float rate) {
	const float rad = 3.14159265f / 180;
	Serpentine(m, mu, rate, false);
	m.speed = 4 * mu / rate; m.top = 28 * mu / rate; m.accel = 14 * mu / (rate * rate);
	m.termMult = 0.25f;
	m.climb.ticks = {4, 0}; m.climb.turn = {8 * rad / rate, 0}; m.climb.ratio = {5, 0}; m.climb.least = {4 * mu, 0}; m.climb.angle = {12 * rad, 0};
	m.climb.endTop = 20 * mu / rate; m.climb.endRun = 10 * mu;
}
} // namespace

KT1_CASE("PRJ-CLIMB-SLOWS", "PARITY: SIFLaanseTacticalMissile01_script.lua TerminalSpeed 20, TerminalDistance 10: it slows from 28 to 20 map units a second in steps of 2.8 every 0.2 s and flies its last part at 20") {
	constexpr float TO_MU = 30.0f / 8;   // elmos a step to map units a second
	for (const bool slows : {true, false}) {
		ProjectileState s = Make();
		Laanse(s.specs[MISSILE], 8, 30);
		if (!slows) s.specs[MISSILE].climb.endTop = s.specs[MISSILE].climb.endRun = 0;
		Field w;
		w.groundHeight = 0;
		const float level = 45 * 3.14159265f / 180, v0 = s.specs[MISSILE].speed;
		w.shots[10] = {{0, 6, 0}, {v0 * std::cos(level), v0 * std::sin(level), 0}, {NONE, V3{480, 0, 0}}};
		w.ttl = 1400;
		s.Created(10, 1, MISSILE, 0, w);
		std::map<int32_t, int32_t> at;   // steps at each top speed, in tenths of a map unit a second
		float fastest = 0, end = 0, from = -1;
		S& t = w.shots[10];
		for (int32_t f = 1; f <= 300 && t.pos.y > 0; ++f) {
			s.GameFrame(f, w);
			w.Move(10);
			end = std::hypot(t.vel.x, t.vel.y) * TO_MU;
			fastest = std::max(fastest, end);
			if (const auto own = s.flights.at(10).top) ++at[static_cast<int32_t>(std::lround(*own * TO_MU * 10))];
			if (from < 0 && s.flights.at(10).terminal) from = std::hypot(480 - t.pos.x, t.pos.y) / 8;
		}
		KT1_CHECK(Near(t.pos.x, 480, 8) && fastest > 27.5f && fastest < 28.01f);
		if (!slows) { KT1_CHECK(at.empty() && end > 27); continue; }
		KT1_CHECK(at.size() == 3 && at[252] == 6 && at[224] == 6 && at[200] > 10);
		KT1_CHECK(end <= 20.01f && end > 19);
		// the script's own sums: it plans 13.7 for the slowing down but its two steps cover 9.5 (0.2 s at 25.2 and at 22.4), and its first wait is a
		// tick short, 2.8: so its last part starts 10 + 4.2 + 2.8 = 17 out, and it meets the target at the lower speed
		KT1_CHECK(Near(from, 17, 1.5f));
	}
}

KT1_CASE("PRJ-CLIMB-SAVE", "a missile saved on any leg of its script flies on as the unbroken one") {
	for (const float weave : {0.0f, 32.0f}) for (const bool slows : {false, true}) {
		ProjectileState s = Make();
		if (slows) Laanse(s.specs[MISSILE], 8, 30);
		else Serpentine(s.specs[MISSILE], 8, 30, true);
		s.specs[MISSILE].zig = weave;
		s.specs[MISSILE].zigEvery = 30;
		Field w;
		w.shots[10] = {{0, 0, 0}, {2, 3, 0}, {NONE, V3{1200, 0, 0}}};
		w.groundHeight = 0;
		s.Created(10, 1, MISSILE, 0, w);
		std::vector<bool> seen(static_cast<size_t>(Leg::Slow) + 1);
		const auto move = [](Field& x) { x.Move(10); };
		for (int32_t f = 1; f <= 400; ++f) {
			const size_t leg = static_cast<size_t>(s.flights.at(10).leg);
			if (!seen[leg]) {
				seen[leg] = true;
				ProjectileState o = Make();
				o.specs = s.specs;
				KT1_CHECK(Loads(Bytes(s), o) && Bytes(o) == Bytes(s));
				Field v = w;
				ProjectileState a = s;
				Field u = w;
				for (int32_t g = f; g < f + 60; ++g) { a.GameFrame(g, u); move(u); o.GameFrame(g, v); move(v); }
				KT1_CHECK(u.shots[10].pos.x == v.shots[10].pos.x && u.shots[10].pos.y == v.shots[10].pos.y && Bytes(a) == Bytes(o));
			}
			s.GameFrame(f, w);
			move(w);
		}
		KT1_CHECK(seen[1] && seen[2] && seen[4] && seen[5] && seen[7] == slows && (slows || seen[3] == (weave > 8)));
	}
}

KT1_CASE("PRJ-CLIMB-DRAWN-OFF", "PARITY: defaultantiprojectile.lua:73-78: a flare ends a missile's script: with a new target it keeps the turn it was given") {
	ProjectileState s = Make();
	Serpentine(s.specs[MISSILE], 8, 30, false);
	Field w;
	w.groundHeight = 0;
	w.shots[10] = {{0, 0, 0}, {2, 3, 0}, {NONE, V3{1200, 0, 0}}};
	s.Created(10, 1, MISSILE, 0, w);
	w.units[7] = {{400, 200, 0}, {}, 1};
	Flight& f = s.flights.at(10);
	ReplaceTarget(f, {7, {}});
	f.turn = 0.07f;
	for (int32_t g = 1; g <= 90; ++g) s.GameFrame(g, w);
	KT1_CHECK(f.leg == Leg::None && f.turn == 0.07f && f.unit == 7);
}

KT1_RATE_CASE("PRJ-CLIMB-WEAVE", "XAS0306's missiles weave 4 map units on the way (MaxZigZag 4): from both its launchers (5 and 9 map units a second) every one comes down within its blast of 3 of the point") {
	const int32_t rate = testCase.StepsPerSecond();
	uint32_t seed = 7;
	for (const float launch : {5.0f, 9.0f}) {
		int32_t down = 0;
		for (int32_t n = 0; n < 100; ++n) {
			ProjectileState s = MakeAt(rate);
			Serpentine(s.specs[MISSILE], 8, rate, true);
			s.specs[MISSILE].speed = launch * 8 / rate;
			s.specs[MISSILE].zig = 32;
			s.specs[MISSILE].zigEvery = rate;
			Field w;
			w.ttl = 25 * rate;   // flight_time_max
			for (int32_t k = 0; k < 400; ++k) { seed = seed * 1664525u + 1013904223u; w.draws.push_back(static_cast<float>(seed >> 8) / 16777216.0f); }
			const Trip t = FlyScript(s, w, 150);
			down += t.hit > 0;
			KT1_CHECK(t.miss < 3);
		}
		KT1_CHECK_EQ(down, 100);
	}
}

KT1_CASE("PRJ-WEAVE-POINT", "PARITY:BAL-ZIGZAG: the weave moves a point one second of top speed ahead, not the target; less within the weave of the target; the ground and the water lift it no higher than the line") {
	const auto FLOOR = [](float, float) { return 4.0f; };   // the surface at 0 and half a map unit
	for (const float away : {480.0f, 960.0f, 2400.0f}) {   // as wide from any distance
		const V3 far = WeavePoint({0, 400, 0}, {away, 400, 0}, {0, 0, 32}, 32, 240, FLOOR);
		KT1_CHECK(Near(far.x, 240, 0.01f) && Near(far.y, 400, 0.01f) && Near(far.z, 32, 0.01f));
	}
	KT1_CHECK(Near(WeavePoint({0, 400, 0}, {16, 400, 0}, {0, 0, 32}, 32, 240, FLOOR).z, 16, 0.01f));
	KT1_CHECK(Near(WeavePoint({0, 10, 0}, {2400, 10, 0}, {0, -32, 0}, 32, 240, FLOOR).y, 4, 0.01f));      // level above the surface: held at the clearance
	KT1_CHECK(Near(WeavePoint({0, 80, 0}, {80, 0, 0}, {0, -8, 0}, 32, 240, FLOOR).y, 80 - 240 / std::sqrt(2.0f), 0.01f));   // a dive: no lower than its own line, and not lifted off it
	const V3 none = WeavePoint({0, 80, 0}, {80, 0, 0}, {0, 0, 0}, 0, 240, FLOOR);
	KT1_CHECK(none.x == 80 && none.y == 0);
}

namespace {
// the elevation, in degrees, of one step of a shot at `at` flying level along x to `aim`, free to turn at once, its weave's height drawn at `draw` (0 to 1) of the range
float Climbs(ProjectileState& s, int32_t def, const V3& at, const V3& aim, float draw, float ground) {
	s.specs[def].turn = 3;
	Field w;
	w.groundHeight = ground;
	w.shots[10] = {at, {4, 0, 0}, {NONE, aim}};
	w.draws = {0.5f, draw, 0.5f};
	s.Created(10, 1, def, 1, w);
	s.GameFrame(1, w);
	const V3 v = w.shots[10].vel;
	return std::atan2(v.y, std::hypot(v.x, v.z)) * 180 / 3.14159265f;
}
} // namespace

KT1_CASE("PRJ-WEAVE-FLIGHT", "PARITY:BAL-ZIGZAG: a weaving shot swings as far to the side a long way out as near, by its top speed, or by its one speed where it gains none") {
	for (const float top : {0.0f, 8.0f}) for (const float away : {300.0f, 1200.0f}) {
		ProjectileState s = Make();
		s.specs[MISSILE].zig = 16; s.specs[MISSILE].top = top; s.specs[MISSILE].accel = top > 0 ? 0.1f : 0;
		s.specs[MISSILE].turn = 3;
		Field w;
		w.shots[10] = {{0, 50, 0}, {4, 0, 0}, {NONE, V3{away, 50, 0}}};
		w.draws = {0.5f, 0.5f, 1.0f};
		s.Created(10, 1, MISSILE, 1, w);
		s.GameFrame(1, w);
		const V3 v = w.shots[10].vel;
		KT1_CHECK(Near(v.z / v.x, 16 / (30 * (top > 0 ? top : 4)), 1e-4f));
	}
}

KT1_CASE("PRJ-WEAVE-FLOOR", "PARITY:BAL-ZIGZAG: the weave takes a level shot no lower than half a map unit over the ground or the sea; a shot kept under water stays below it") {
	ProjectileState s = Make();
	s.specs[MISSILE].zig = 40;
	KT1_CHECK(Near(Climbs(s, MISSILE, {0, 10, 0}, {1200, 10, 0}, 0, 0), -std::atan2(6.0f, 120.0f) * 180 / 3.14159265f, 0.2f));      // to 4 over the ground
	ProjectileState sea = Make();
	sea.specs[MISSILE].zig = 40;
	KT1_CHECK(Near(Climbs(sea, MISSILE, {0, 10, 0}, {1200, 10, 0}, 0, -200), -std::atan2(6.0f, 120.0f) * 180 / 3.14159265f, 0.2f));      // to 4 over the sea
	ProjectileState sub = Make();
	sub.specs[MISSILE].zig = 40; sub.specs[MISSILE].under = true;
	KT1_CHECK(Climbs(sub, MISSILE, {0, -4, 0}, {1200, 0, 0}, 1, -200) <= 0.01f);   // drawn 40 up, it runs level at a quarter below the surface
}

KT1_CASE("PRJ-WEAVE-FLOOR-AHEAD", "PARITY:BAL-ZIGZAG, faf-re projectile/Projectile.cpp:1296-1325: the ground that limits the weave is the one under the point steered at, not under the shot") {
	struct Bank : Field {
		bool ahead = true;
		float Ground(float x, float) override { return (x > 60) == ahead ? 40.0f : 0.0f; }
	};
	for (const bool ahead : {true, false}) {   // a bank 40 high under the point 120 ahead, or under the shot
		ProjectileState s = Make();
		s.specs[MISSILE].zig = 40; s.specs[MISSILE].turn = 3;
		Bank w;
		w.ahead = ahead;
		w.shots[10] = {{0, 50, 0}, {4, 0, 0}, {NONE, V3{1200, 50, 0}}};
		w.draws = {0.5f, 0, 0.5f};   // 40 down
		s.Created(10, 1, MISSILE, 1, w);
		s.GameFrame(1, w);
		const V3 v = w.shots[10].vel;
		KT1_CHECK(Near(v.y / v.x, (ahead ? -6.0f : -40.0f) / 120, 1e-3f));   // to 44, or all the way to 10
	}
}

KT1_CASE("PRJ-WEAVE-TORPEDO", "PARITY:BAL-ZIGZAG: a torpedo under water weaves down as far as up, though its def does not say it stays there") {
	ProjectileState up = Make(), down = Make();
	up.specs[MISSILE].zig = down.specs[MISSILE].zig = 8;
	const float rises = Climbs(up, MISSILE, {0, -40, 0}, {400, -40, 0}, 1, -200), falls = Climbs(down, MISSILE, {0, -40, 0}, {400, -40, 0}, 0, -200);
	KT1_CHECK(rises > 3 && Near(rises, -falls, 0.01f));
}

KT1_CASE("PRJ-NO-LIFT", "PARITY:BAL-ZIGZAG: a shot without a weave flies straight at its aim: at a point on the ground, and at a hill in between, which it hits") {
	struct Hill : Field { float Ground(float x, float) override { return x > 300 && x < 400 ? 100.0f : 0.0f; } };
	for (const bool hill : {false, true}) {
		ProjectileState s = Make();
		s.specs[MISSILE].zig = 0; s.specs[MISSILE].turn = 3;
		Hill over; Field flat;
		Field& w = hill ? over : flat;
		w.groundHeight = 0;
		w.shots[10] = {{0, 60, 0}, {4, 0, 0}, {NONE, V3{600, hill ? 60.0f : 0.0f, 0}}};
		s.Created(10, 1, MISSILE, 1, w);
		V3& p = w.shots[10].pos;
		int32_t f = 0;
		while (++f < 400 && p.y > w.Ground(p.x, 0)) { s.GameFrame(f, w); const V3 v = w.shots[10].vel; p = {p.x + v.x, p.y + v.y, p.z + v.z}; }
		KT1_CHECK(hill ? p.x > 300 && p.x < 310 : Near(p.x, 600, 4));
	}
}

KT1_CASE("PRJ-WEAVE-LANDS", "the game's weaving shots, each at its own numbers: all of 100 come down on a point on the ground, and all of 100 reach a unit") {
	struct Shot { const char* name; float speed, top, accel, turn, zig, every, far; bool loft; };
	// map units, seconds, degrees; as in defs-played.json. A turn of 0 is the rule's own 25 a second
	const Shot shots[] = {{"t2_air_gun_x", 35, 0, 0, 25, 5, 1, 20, false}, {"t2_air_fb_x", 50, 50, 6, 360, 2, 0.2f, 28, false},
		{"hum_cmd_tml", 3, 14, 3, 25, 1, 1, 100, true}, {"t2_land_mml_x", 3, 18, 9, 25, 1, 1, 60, true}, {"t2_land_mml_a", 3, 20, 5, 25, 1, 1, 60, true}};
	uint32_t seed = 11;
	for (const Shot& g : shots) for (const bool unit : {false, true}) {
		int32_t down = 0;
		float worst = 0;
		for (int32_t n = 0; n < 100; ++n) {
			ProjectileState s = Make();
			Spec& m = s.specs[MISSILE];
			constexpr float MU = 8, SPS = 30, RAD = 3.14159265f / 180;
			m.speed = g.speed * MU / SPS; m.top = g.top * MU / SPS; m.accel = g.accel * MU / (SPS * SPS); m.turn = g.turn * RAD / SPS;
			m.zig = g.zig * MU; m.zigEvery = static_cast<int32_t>(g.every * SPS + 0.5f); m.loft = g.loft;
			Field w;
			w.groundHeight = 0;
			w.units[2] = {{g.far * MU, 6, 0}, {}, 1};
			w.shots[10] = {{0, 8, 0}, {m.speed * (g.loft ? 0.7f : 1), g.loft ? m.speed * 0.7f : 0, 0}, unit ? ShotTarget{2, {}} : ShotTarget{NONE, V3{g.far * MU, 0, 0}}};
			for (int32_t k = 0; k < 900; ++k) { seed = seed * 1664525u + 1013904223u; w.draws.push_back(static_cast<float>(seed >> 8) / 16777216.0f); }
			s.Created(10, 1, MISSILE, 0, w);
			V3& p = w.shots[10].pos;
			float miss = 1e9f;
			bool hit = false;
			for (int32_t f = 1; f <= 900 && !hit; ++f) {
				s.GameFrame(f, w);
				const V3 v = w.shots[10].vel;
				p = {p.x + v.x, p.y + v.y, p.z + v.z};
				miss = std::min(miss, std::hypot(p.x - g.far * MU, p.y - (unit ? 6.0f : 0.0f), p.z) / MU);
				hit = p.y <= 0 || (unit && miss < 1);
			}
			down += hit && miss < 2;
			worst = std::max(worst, miss);
		}
		std::printf("%s %s: %d of 100, worst %.2f\n", g.name, unit ? "unit" : "ground", down, static_cast<double>(worst));
		KT1_CHECK_EQ(down, 100);
	}
}
