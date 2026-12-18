/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 zigzag weave (07-055): the re-roll interval and its script overrides, at 8 elmos a map unit and 30 steps a second.

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

#include "Game/KT1/Core/Projectiles/ProjectileState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Projectiles;

struct U { V3 pos, vel; int32_t ally = 0; bool collides = true; bool dead = false; };
struct S { V3 pos, vel; ShotTarget target; float gravity = 0; };

class Field final : public World {
public:
	std::map<int32_t, U> units;
	std::map<int32_t, S> shots;
	std::vector<float> draws;      // what Random gives, in order; then 0.5
	size_t drawn = 0;
	bool airOrSub = true;
	bool UnitAirOrSub(int32_t) override { return airOrSub; }
	bool ShotPosition(int32_t p, V3& v) override { if (!shots.count(p)) return false; v = shots[p].pos; return true; }
	bool ShotVelocity(int32_t p, V3& v) override { if (!shots.count(p)) return false; v = shots[p].vel; return true; }
	void SetShotVelocity(int32_t p, const V3& v) override { shots[p].vel = v; }
	void SetShotGravity(int32_t p, float g) override { shots[p].gravity = g; }
	ShotTarget TargetOf(int32_t p) override { return shots[p].target; }
	bool UnitValid(int32_t u) override { return units.count(u) != 0; }
	bool UnitDead(int32_t u) override { return units[u].dead; }
	bool UnitPosition(int32_t u, V3& v) override { if (!units.count(u)) return false; v = units[u].pos; return true; }
	bool UnitMid(int32_t u, V3& v) override { return UnitPosition(u, v); }
	bool UnitVelocity(int32_t u, V3& v) override { v = units[u].vel; return true; }
	int32_t AllyTeam(int32_t u) override { return units.count(u) ? units[u].ally : NONE; }
	float Radius(int32_t) override { return 8; }
	float Heading(int32_t) override { return 0; }
	void UnitBox(int32_t, float& sx, float& sy, float& sz, float& cy, float& cz) override { sx = 20; sy = 20; sz = 40; cy = 0; cz = 0; }   // DESIGN fixture (was SizeBox)
	bool Passable(int32_t) override { return true; }
	void UnitsInCylinder(float, float, float, std::vector<int32_t>& out) override { out.clear(); for (const auto& kv : units) out.push_back(kv.first); }
	bool Collides(int32_t u) override { return units[u].collides; }
	void SetCollides(int32_t u, bool on) override { units[u].collides = on; }
	float Ground(float, float) override { return -1000; }
	float Random() override { return drawn < draws.size() ? draws[drawn++] : 0.5f; }
};

constexpr int32_t MISSILE = 1, TORPEDO = 2;

bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
// the Lua getters' effective values: a flight's override, else its spec's, converted back
float EffZigMu(const ProjectileState& s, const Flight& f) { return f.zig.value_or(s.specs[f.def].zig) / s.values.elmosPerMu; }
float EffZigSeconds(const ProjectileState& s, const Flight& f) {
	return static_cast<float>(f.zigEvery.value_or(s.specs[f.def].zigEvery)) / static_cast<float>(s.values.stepsPerSecond);
}

ProjectileState Make() {
	ProjectileState s;
	s.trig = {[](float a) { return std::sin(a); }, [](float a) { return std::cos(a); }, [](float a) { return std::acos(a); },
		[](float a) { return std::atan(a); }, [](float a, float b) { return std::pow(a, b); }, 3.14159265f};
	Values& v = s.values;
	v.elmosPerMu = 8; v.stepsPerSecond = 30; v.stepsPerTick = 3; v.sweepSteps = 30;
	v.waterLevel = -4; v.groundClearance = 8; v.zeroTurn = 0.01f; v.shellGravity = 0.1f; v.highArc = 1.0f;
	v.hasTorpDrop = true; v.entryStopTicks = 2; v.sinkDepth = 1; v.runDepth = 2; v.ramp = {{2, 0}, {6, 4}};
	s.specs.resize(3);
	Spec m;
	m.flight = m.steer = true; m.turn = 0.1f; m.speed = 4;
	m.zig = 1.05f * v.elmosPerMu;                                        // 1.05 mu: 8.4 elmos
	m.zigEvery = ZigIntervalSteps(1.05f, v.stepsPerSecond);
	s.specs[MISSILE] = m;
	Spec t = m;
	t.water = t.under = true;
	s.specs[TORPEDO] = t;
	return s;
}
} // namespace

KT1_CASE("PRJ-ZIG-REDRAW", "07-055: spec 1.05mu/1.05s is 8.4 elmos every 32 steps; step 1 draws three and sets the next roll at 33, steps 2-32 draw nothing, step 33 re-rolls; an interval of 0 draws nothing") {
	ProjectileState s = Make();
	Field w;
	w.units[2] = {{400, 50, 0}, {0, 0, 0}, 1};
	w.shots[10] = {{0, 50, 0}, {0, 0, 4}, {2, {}}};
	w.draws = {1.0f, 0.0f, 0.5f, 0.0f, 1.0f, 0.5f, 0.5f, 0.5f, 0.5f};
	KT1_CHECK(Near(s.specs[MISSILE].zig, 8.4f) && s.specs[MISSILE].zigEvery == 32);
	s.Created(10, 1, MISSILE, 1, w);
	s.GameFrame(1, w);
	KT1_CHECK(w.drawn == 3 && s.flights[10].offsets == 1 && *s.flights[10].nextZig == 33);
	KT1_CHECK(Near(s.flights[10].off.x, 8.4f) && Near(s.flights[10].off.y, -8.4f) && Near(s.flights[10].off.z, 0));
	for (int32_t step = 2; step <= 32; ++step) s.GameFrame(step, w);
	KT1_CHECK(w.drawn == 3 && s.flights[10].offsets == 1);
	s.GameFrame(33, w);
	KT1_CHECK(w.drawn == 6 && s.flights[10].offsets == 2 && *s.flights[10].nextZig == 65);
	KT1_CHECK(Near(s.flights[10].off.x, -8.4f) && Near(s.flights[10].off.y, 8.4f));
	w.shots[11] = {{0, 50, 0}, {0, 0, 4}, {2, {}}};
	s.Created(11, 1, MISSILE, 34, w);
	s.flights[10].zigEvery = ZigIntervalSteps(0, s.values.stepsPerSecond);
	s.flights[11].zigEvery = 0;
	const size_t before = w.drawn;
	s.GameFrame(34, w);
	s.GameFrame(35, w);
	s.GameFrame(36, w);
	KT1_CHECK(!s.flights[10].nextZig && s.flights[10].off.x == 0 && s.flights[10].off.y == 0);
	KT1_CHECK(ZigIntervalSteps(1.049f, 30) == 31 && ZigIntervalSteps(1.05f, 60) == 63);
	KT1_CHECK(ZigIntervalSteps(0.001f, 30) == 1 && ZigIntervalSteps(-1.0f, 30) == 0);
	KT1_CHECK(w.drawn == before && s.flights[11].offsets == 0 && !s.flights[11].nextZig);
	KT1_CHECK(s.flights[11].off.x == 0 && s.flights[11].off.y == 0 && s.flights[11].off.z == 0);
}

KT1_CASE("PRJ-ZIG-SCRIPT", "07-055: an amplitude override only (4.2mu) keeps the spec interval and an interval override only keeps the spec amplitude; the effective values follow override else spec, converted back") {
	{
		ProjectileState s = Make();
		Field w;
		w.units[2] = {{400, 50, 0}, {0, 0, 0}, 1};
		w.shots[10] = {{0, 50, 0}, {0, 0, 4}, {2, {}}};
		w.draws = {1.0f, 1.0f, 1.0f, 0.5f, 0.5f, 0.5f};
		s.Created(10, 1, MISSILE, 1, w);
		s.flights[10].zig = 4.2f * s.values.elmosPerMu;   // ChangeMaxZigZag(4.2mu -> 33.6 elmos)
		KT1_CHECK(!s.flights[10].zigEvery.has_value());
		KT1_CHECK(Near(EffZigMu(s, s.flights[10]), 4.2f) && Near(EffZigSeconds(s, s.flights[10]), 32.0f / 30.0f));
		s.GameFrame(1, w);
		KT1_CHECK(w.drawn == 3 && Near(s.flights[10].off.x, 33.6f) && Near(s.flights[10].off.y, 33.6f) && Near(s.flights[10].off.z, 33.6f));
		KT1_CHECK(*s.flights[10].nextZig == 33);   // the spec's 32 steps on
	}
	{
		ProjectileState s = Make();
		Field w;
		w.units[2] = {{400, 50, 0}, {0, 0, 0}, 1};
		w.shots[10] = {{0, 50, 0}, {0, 0, 4}, {2, {}}};
		w.draws = {1.0f, 0.0f, 0.5f, 0.0f, 1.0f, 0.5f, 0.5f, 0.5f, 0.5f};
		s.Created(10, 1, MISSILE, 1, w);
		s.flights[10].zigEvery = ZigIntervalSteps(0.42f, s.values.stepsPerSecond);
		KT1_CHECK(!s.flights[10].zig.has_value() && s.flights[10].zigEvery == 13);
		KT1_CHECK(Near(EffZigMu(s, s.flights[10]), 1.05f) && Near(EffZigSeconds(s, s.flights[10]), 13.0f / 30.0f));
		s.GameFrame(1, w);
		KT1_CHECK(w.drawn == 3 && Near(s.flights[10].off.x, 8.4f) && *s.flights[10].nextZig == 14);   // the spec amplitude, 13 steps on
		for (int32_t step = 2; step <= 13; ++step) s.GameFrame(step, w);
		KT1_CHECK(w.drawn == 3 && s.flights[10].offsets == 1);
		s.GameFrame(14, w);
		KT1_CHECK(w.drawn == 6 && s.flights[10].offsets == 2 && *s.flights[10].nextZig == 27);
	}
}

KT1_CASE("PRJ-ZIG-TORP-TAPER", "07-055: a water-phase torpedo re-roll has no y offset with x and z rolled; a target nearer than the amplitude scales the offset by distance over amplitude") {
	ProjectileState s = Make();
	s.specs[TORPEDO].zig = 4.2f * s.values.elmosPerMu;   // 33.6 elmos
	s.specs[TORPEDO].zigEvery = 4;
	const float zig = s.specs[TORPEDO].zig;
	Field w;
	w.units[2] = {{zig / 2, -8, 0}, {0, 0, 0}, 1};   // half the amplitude from the shot's place below
	w.shots[10] = {{0, 20, 0}, {0, 0, 4}, {2, {}}};
	w.draws = {1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.5f, 0.5f, 0.5f};
	s.Created(10, 1, TORPEDO, 1, w);
	s.GameFrame(2, w);
	KT1_CHECK(!s.flights[10].wet && w.drawn == 0);
	w.shots[10].pos.y = -8;
	s.GameFrame(3, w);
	KT1_CHECK(s.flights[10].wet && w.drawn == 3 && *s.flights[10].nextZig == 7);
	KT1_CHECK(Near(s.flights[10].off.x, zig) && s.flights[10].off.y == 0 && Near(s.flights[10].off.z, -zig));
	KT1_CHECK(Near(s.flights[10].lastOff.x, zig * 0.5f / 8) && s.flights[10].lastOff.y == 0 && Near(s.flights[10].lastOff.z, -zig * 0.5f / 8));
	s.GameFrame(4, w);
	s.GameFrame(5, w);
	s.GameFrame(6, w);
	KT1_CHECK(w.drawn == 3);
	s.GameFrame(7, w);
	KT1_CHECK(w.drawn == 6 && Near(s.flights[10].off.x, -zig) && s.flights[10].off.y == 0 && Near(s.flights[10].off.z, zig));
	KT1_CHECK(s.flights[10].lastOff.y == 0 && Near(s.flights[10].lastOff.x, -zig * 0.5f / 8));
}

KT1_CASE("BAL-LOST-WIRED", "PARITY:BAL-LOST: a shot at a ground or surface unit keeps steering at its last aim when the unit is gone; one at an air or sub unit is lost") {
	for (const bool air : {false, true}) {
		ProjectileState s = Make();
		s.specs[MISSILE].zig = 0;
		Field w;
		w.airOrSub = air;
		w.units[2] = {{400, 50, 0}, {0, 0, 0}, 1};
		w.shots[10] = {{0, 50, 0}, {0, 0, 4}, {2, {}}};
		s.Created(10, 1, MISSILE, 1, w);
		KT1_CHECK(s.flights[10].keepLastAim == !air);
		s.GameFrame(1, w);
		KT1_CHECK(s.flights[10].heldAim && Near(s.flights[10].heldAim->x, 400));
		w.units.erase(2);
		const V3 before = w.shots[10].vel;
		s.GameFrame(2, w);
		KT1_CHECK(s.flights[10].lost == air);
		if (!air) KT1_CHECK(w.shots[10].vel.x > before.x);   // still turning toward x 400
	}
}
