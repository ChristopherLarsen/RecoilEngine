/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 czar shield cases: the named personal variant (UAA0310 CzarShield), numbers worked by hand.

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Shields/ShieldBook.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Shields;

struct P { float x, y, z; int32_t ally; };

class Field final : public ShieldWorld, public ShotWorld {
public:
	std::map<int32_t, P> units, shots;
	std::vector<int32_t> deleted;
	static bool Get(const std::map<int32_t, P>& m, int32_t id, float (&p)[3]) {
		const auto it = m.find(id);
		if (it == m.end()) return false;
		p[0] = it->second.x; p[1] = it->second.y; p[2] = it->second.z;
		return true;
	}
	bool Position(int32_t u, float (&p)[3]) override { return Get(units, u, p); }
	bool MidPosition(int32_t u, float (&p)[3]) override { return Get(units, u, p); }
	bool east = false;   // the unit points along +x, else along +z
	bool Frame(int32_t u, UnitFrame& f) override {
		f = {};
		if (east) {
			const float turned[3][3] = {{0, 0, -1}, {0, 1, 0}, {1, 0, 0}};
			for (int i = 0; i < 3; ++i) std::copy(turned[i], turned[i] + 3, f.axis[i]);
		}
		return Get(units, u, f.pos);
	}
	int32_t AllyTeam(int32_t u) override { return units.count(u) ? units[u].ally : NONE; }
	bool TeamsAllied(int32_t a, int32_t b) override { return units[a].ally == units[b].ally; }
	float ArmourMult(const std::string&, const std::string&) override { return 1; }
	bool ShotPosition(int32_t p, float (&v)[3]) override { return Get(shots, p, v); }
	void DeleteShot(int32_t p) override { deleted.push_back(p); }
};

constexpr int32_t CZAR = 1;
constexpr int32_t SHOT = 1;

ShieldState Make() {
	ShieldState s;
	s.stepsPerSecond = 30;
	s.defs.resize(2);
	s.hasDef.assign(2, false);
	ShieldDef& d = s.defs[CZAR];
	d.kind = KindOf("air_hull");
	d.max = 31500;
	d.regen = 252;
	d.regenDelay = 2.1f;
	d.recharge = 105;
	d.drainRecharge = 5.25f;
	s.hasDef[CZAR] = true;
	return s;
}

ShieldBook Book() {
	ShieldBook b;
	b.shots.resize(2);
	b.shots[SHOT] = {true, 40, -1, "kinetic", false, 0, false, false};
	return b;
}

} // namespace

KT1_CASE("SHD-CZAR-EXCESS", "czar is a named personal shield: the excess passes and a drained shield collapses for its recharge time") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	KT1_CHECK(KindOf("air_hull") == Kind::Czar);
	KT1_CHECK(KindOf("czar") == Kind::Czar);
	KT1_CHECK(KindOf("nope") == Kind::Other);
	ShieldState s = Make();
	ShieldBook b = Book();
	Field w;
	w.units[5] = {0, 0, 0, 0};
	s.UnitCreated(5, CZAR);
	bool stopped = false;
	KT1_CHECK_EQ(b.PreDamaged(s, {5, NONE, SHOT, NONE, 7}, 20000, 100, stopped, w, w), 0.0f);
	KT1_CHECK(stopped);
	KT1_CHECK_EQ(s.Find(5)->health, 11500.0f);
	KT1_CHECK(s.Find(5)->up);
	KT1_CHECK_EQ(b.PreDamaged(s, {5, NONE, SHOT, NONE, 7}, 20000, 100, stopped, w, w), 8500.0f);
	KT1_CHECK(stopped);
	KT1_CHECK(!s.Find(5)->up && s.Find(5)->collapsed);
	KT1_CHECK_EQ(s.Find(5)->upAt, 100 + 3150);
}

KT1_CASE("SHD-CZAR-RECHARGE", "a collapsed czar stays down until its recharge step, then returns at full health and regenerates after its delay") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	ShieldBook b = Book();
	Field w;
	w.units[5] = {0, 0, 0, 0};
	s.UnitCreated(5, CZAR);
	bool stopped = false;
	KT1_CHECK_EQ(b.PreDamaged(s, {5, NONE, SHOT, NONE, 7}, 40000, 200, stopped, w, w), 8500.0f);
	Shield& sh = *s.Find(5);
	KT1_CHECK(!sh.up && sh.collapsed);
	KT1_CHECK_EQ(sh.upAt, 200 + 3150);
	StepInputs in;
	in.upkeepRequested = true;
	StepShield(s, sh, 3349, in);
	KT1_CHECK(!sh.up);
	const uint8_t ev = StepShield(s, sh, 3350, in);
	KT1_CHECK(sh.up && (ev & static_cast<uint8_t>(StepEvent::Up)));
	KT1_CHECK(!sh.collapsed);
	KT1_CHECK_EQ(sh.health, 31500.0f);
	KT1_CHECK_EQ(b.PreDamaged(s, {5, NONE, SHOT, NONE, 7}, 3150, 3400, stopped, w, w), 0.0f);
	KT1_CHECK(stopped);
	KT1_CHECK_EQ(sh.health, 28350.0f);
	KT1_CHECK_EQ(sh.regenAt, 3400 + 63);
	StepShield(s, sh, 3462, in);
	KT1_CHECK_EQ(sh.health, 28350.0f);
	StepShield(s, sh, 3463, in);
	KT1_CHECK_EQ(sh.health, 28350.0f + 252.0f / 30.0f);
	const float before = sh.health;
	StepShield(s, sh, 3464, in);
	KT1_CHECK_EQ(sh.health, before + 252.0f / 30.0f);
}

KT1_CASE("SHD-CZAR-IMPACT", "the czar impact mesh is the top or bottom only past a y of 1, the side mesh within it") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	KT1_CHECK(CzarImpactOf(1.0f) == CzarImpact::Side);
	KT1_CHECK(CzarImpactOf(1.5f) == CzarImpact::Top);
	KT1_CHECK(CzarImpactOf(-1.0f) == CzarImpact::Side);
	KT1_CHECK(CzarImpactOf(-1.5f) == CzarImpact::Bottom);
	KT1_CHECK(CzarImpactOf(0.0f) == CzarImpact::Side);
}

KT1_CASE("SHD-WORN-HIT-POINT", "a hit on a worn shield is shown where the shot is; a beam's at the shield's edge towards the shooter; else at the middle") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	s.defs[CZAR].radius = 104;
	ShieldBook b = Book();
	Field w;
	w.units[5] = {0, 200, 0, 0};
	w.units[7] = {0, 0, 0, 1};
	w.shots[3] = {80, 190, 10, 1};
	s.UnitCreated(5, CZAR);
	bool stopped = false;
	const auto shown = [&](int32_t projectile, int32_t attacker) {
		s.notes.clear();
		b.PreDamaged(s, {5, NONE, SHOT, projectile, attacker}, 10, 100, stopped, w, w);
		KT1_CHECK(!s.notes.empty() && s.notes[0].kind == NoteKind::Hit && s.notes[0].hasPoint);
		return s.notes.empty() ? Note{} : s.notes[0];
	};
	const Note shot = shown(3, 7), beam = shown(NONE, 7), bare = shown(NONE, NONE);
	KT1_CHECK(shot.p[0] == 80 && shot.p[1] == 190 && shot.p[2] == 10);
	KT1_CHECK(beam.p[0] == 0 && beam.p[1] == 96 && beam.p[2] == 0);
	KT1_CHECK(bare.p[0] == 0 && bare.p[1] == 200 && bare.p[2] == 0);
}

KT1_CASE("SHD-CZAR-HULL-POINT", "owner 2026-12-23: a beam on a dome round the hull is shown where it enters the dome, which turns with the unit; the dome is its hit volume while it is up") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	s.defs[CZAR].radius = 104;
	s.defs[CZAR].hull = {{40, 20, 100}, {0, 16, 0}};   // DESIGN: half width, height, length; its middle 16 up
	ShieldBook b = Book();
	Field w;
	w.units[5] = {0, 200, 0, 0};       // aimed at its underside, inside the dome
	w.units[7] = {0, 0, 0, 1};
	w.units[8] = {1000, 200, 0, 1};
	w.units[9] = {0, 210, 0, 1};
	s.UnitCreated(5, CZAR);
	bool stopped = false;
	const auto at = [&](int32_t attacker, float x, float y, float z) {
		s.notes.clear();
		b.PreDamaged(s, {5, NONE, SHOT, NONE, attacker}, 10, 100, stopped, w, w);
		if (s.notes.empty() || !s.notes[0].hasPoint) return false;
		const auto& p = s.notes[0].p;
		return std::fabs(p[0] - x) < 0.01f && std::fabs(p[1] - y) < 0.01f && std::fabs(p[2] - z) < 0.01f;
	};
	KT1_CHECK(at(7, 0, 196, 0));       // from below: its lowest point, 216 - 20
	KT1_CHECK(at(8, 24, 200, 0));      // from the side, 16 under the middle: 40 * sqrt(1 - (16 / 20)^2)
	KT1_CHECK(at(9, 0, 200, 0));       // a shooter inside it: the middle
	w.east = true;
	KT1_CHECK(at(8, 60, 200, 0));      // from ahead: 100 * 0.6
	KT1_CHECK(SphereWearers(s) == std::vector<int32_t>{5});
	s.Find(5)->up = false;
	KT1_CHECK(SphereWearers(s).empty());
}
