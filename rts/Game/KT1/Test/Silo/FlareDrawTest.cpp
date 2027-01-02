/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Silo core cases: a missile defence's flare draws a launcher building's missiles (PARITY:lua/defaultantiprojectile.lua:67-123).

#include <cmath>
#include <vector>

#include "Game/KT1/Core/Defence/DefenceState.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Core/Silo/MissilePath.h"
#include "Game/KT1/Core/Silo/SiloState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Silo;
using KT1::Core::Defence::FlareAt;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::WalkIn;
using KT1::Core::Registry::WalkOut;
using KT1::Core::Registry::Writer;

constexpr float FPS = 30, MU = 8, OUTER = 188;
int asked = 0;
float Sin(float a) { return std::sin(a); }
float Zero() { ++asked; return 0; }
float One() { return 1; }

// flies 1600 elmos along x at 20 a step from step 0, at a height of 100
Missile Flying(int32_t ally, float z = 0) {
	Missile m;
	m.kind = static_cast<int32_t>(Kind::Tactical);
	m.ally = ally; m.def = 1; m.owner = 7; m.target = 9; m.health = 2;
	m.x = 1600; m.y = 100; m.z = z; m.sz = z; m.sy = 100;
	m.hitFrame = 80;
	Straight(m, 100, FPS);
	return m;
}
State Make(const std::vector<Missile>& list) {
	State s;
	s.defs.resize(2);
	s.values.tacticalSpeed = 12;
	for (const Missile& m : list) {
		s.all[s.nextMissile] = m;
		s.missiles.push_back(s.nextMissile++);
	}
	return s;
}
FlareAt Flare(int32_t projectile, float x, float y, float z) { return {projectile, 0, {x, y, z}, OUTER, 0}; }
void Draw(State& s, std::vector<FlareAt>& flares, int32_t f, RandomFn random = Zero) { DrawToFlares(s, flares, f, FPS, MU, Sin, random); }
bool Near(float a, float b) { return std::abs(a - b) < 0.5f; }
}

KT1_CASE("SILO-FLARE-DRAWS", "an enemy tactical missile inside the sphere turns to the flare from where it is; a friendly, a strategic, a redirected and a far one do not") {
	Missile strategic = Flying(1), redirected = Flying(1), waiting = Flying(1);
	strategic.kind = static_cast<int32_t>(Kind::Strategic);
	redirected.redirected = true;
	waiting.launchFrame = 50; waiting.hitFrame = 130;
	State s = Make({Flying(1), Flying(0), strategic, redirected, waiting, Flying(1, 300)});
	std::vector<FlareAt> flares = {Flare(100, 900, 100, 0)};
	asked = 0;
	Draw(s, flares, 40);   // the missile is at 800: 100 from the flare
	const Missile& m = s.all[1];
	KT1_CHECK(m.Alive() && m.Drawn() && !m.redirected);
	KT1_CHECK(Near(m.sx, 800) && m.x == 900 && m.z == 0 && m.y == 100);
	KT1_CHECK_EQ(m.launchFrame, 40);
	KT1_CHECK_EQ(m.target, -1);
	KT1_CHECK_EQ(m.hitFrame, 71);    // 12.5 map units at 12 a second
	KT1_CHECK_EQ(m.killAt, 71);
	KT1_CHECK_EQ(asked, 1);
	KT1_CHECK_EQ(flares[0].drawn, 1);
	for (int32_t id = 2; id <= 6; ++id) KT1_CHECK(!s.all[id].Drawn() && s.all[id].Alive());
	float x, z;
	PositionAt(m, 40, 4.2f, FPS, MU, Sin, x, z);
	KT1_CHECK(Near(x, 800) && z == 0);
	PositionAt(m, 55, 4.2f, FPS, MU, Sin, x, z);
	KT1_CHECK(x > 830 && x < 870 && z == 0);   // it no longer weaves
}

KT1_CASE("SILO-FLARE-ALLIED", "teams not locked: a flare leaves the missile of an allied ally team with another number alone") {
	State s = Make({Flying(1)});
	std::vector<FlareAt> flares = {Flare(100, 900, 100, 0)};
	DrawToFlares(s, flares, 40, FPS, MU, Sin, Zero, [](int32_t, int32_t) { return true; });
	KT1_CHECK(!s.all[1].Drawn() && flares[0].drawn == 0);
	Draw(s, flares, 40);
	KT1_CHECK(s.all[1].Drawn());
}

KT1_CASE("SILO-FLARE-CAP", "a flare draws three and no fourth; rockets it drew count to the same three; a missile is drawn once") {
	State s = Make({Flying(1), Flying(1, 10), Flying(1, 20), Flying(1, 30)});
	std::vector<FlareAt> flares = {Flare(100, 900, 100, 0)};
	Draw(s, flares, 40);
	KT1_CHECK(s.all[1].Drawn() && s.all[2].Drawn() && s.all[3].Drawn() && !s.all[4].Drawn());
	KT1_CHECK_EQ(flares[0].drawn, 3);
	flares.push_back(Flare(101, 900, 100, 60));   // the next flare takes the one left over, and only that
	const int32_t kill = s.all[1].killAt;
	Draw(s, flares, 41);
	KT1_CHECK(s.all[4].Drawn() && s.all[1].killAt == kill);
	KT1_CHECK_EQ(flares[1].drawn, 1);
	State t = Make({Flying(1), Flying(1, 10)});
	std::vector<FlareAt> shared = {Flare(100, 900, 100, 0)};
	shared[0].drawn = 2;   // two rockets
	Draw(t, shared, 40);
	KT1_CHECK(t.all[1].Drawn() && !t.all[2].Drawn());
	KT1_CHECK_EQ(shared[0].drawn, 3);
}

KT1_CASE("SILO-FLARE-TOUCH", "a missile that touches the flare is destroyed at once, drawn or not, the three full or not; height counts") {
	State s = Make({Flying(1), Flying(1, 100)});
	std::vector<FlareAt> flares = {Flare(100, 805, 100, 0)};
	flares[0].drawn = 3;
	Draw(s, flares, 40);
	KT1_CHECK_EQ(s.all[1].dead, static_cast<int32_t>(Dead::ShotDown));
	KT1_CHECK(s.all[2].Alive() && !s.all[2].Drawn());
	KT1_CHECK_EQ(flares[0].drawn, 3);
	State high = Make({Flying(1)});
	std::vector<FlareAt> under = {Flare(100, 800, 60, 0)}, below = {Flare(100, 800, -100, 0)};
	Draw(high, below, 40);   // 200 lower: outside the sphere
	KT1_CHECK(high.all[1].Alive() && !high.all[1].Drawn());
	Draw(high, under, 40);
	KT1_CHECK(high.all[1].Alive() && high.all[1].Drawn());
	Missile old = Flying(1);   // an old save's: no height, the level distance
	old.way.clear(); old.up.clear();
	State flat = Make({old});
	Draw(flat, below, 40);
	KT1_CHECK_EQ(flat.all[1].dead, static_cast<int32_t>(Dead::ShotDown));
}

KT1_CASE("SILO-FLARE-KILL-STEP", "it is destroyed 1.05 to 1.55 s after the draw, or where it reaches the flare's place; never later than its hit there") {
	std::vector<FlareAt> flares = {Flare(100, 980, 100, 0)};   // 180 away: 22.5 map units, 56 steps
	State first = Make({Flying(1)}), last = Make({Flying(1)});
	Draw(first, flares, 40);
	KT1_CHECK_EQ(first.all[1].killAt, 71);   // 1.05 s is 31.5 steps, as a float just under: 31, as for the ordinary rockets
	flares[0].drawn = 0;
	Draw(last, flares, 40, One);
	KT1_CHECK_EQ(last.all[1].killAt, 87);
	KT1_CHECK_EQ(last.all[1].hitFrame, 96);
	State late = Make({Flying(1)});   // a step before it would have hit
	flares[0] = Flare(100, 1500, 100, 0);
	Draw(late, flares, 79);
	KT1_CHECK(late.all[1].Drawn() && late.all[1].killAt > 80 && late.all[1].killAt <= late.all[1].hitFrame);
	State landed = Make({Flying(1)});
	flares[0].drawn = 0;
	Draw(landed, flares, 80);         // it lands in this step
	KT1_CHECK(landed.all[1].Alive() && !landed.all[1].Drawn());
}

KT1_CASE("SILO-FLARE-SAVE", "the kill step is saved (version 8); a version 7 record's missile is not drawn") {
	State s = Make({Flying(1)});
	std::vector<FlareAt> flares = {Flare(100, 900, 100, 0)};
	Draw(s, flares, 40);
	Writer w;
	WalkOut a(w);
	a(s);
	Reader r(w.Bytes());
	State t;
	WalkIn in(r, SAVE_VERSION);
	in(t);
	KT1_CHECK(in.Ok() && r.AtEnd());
	KT1_CHECK_EQ(t.all.at(1).killAt, s.all[1].killAt);
	KT1_CHECK(t.all.at(1).up == s.all[1].up && t.all.at(1).hitFrame == s.all[1].hitFrame);

	struct MissileV7 {
		Missile m;
		void Walk(WalkOut& o) {
			o(m.kind, m.dead, m.owner, m.team, m.ally, m.def, m.x, m.y, m.z, m.sx, m.sz, m.dist, m.gx, m.gz, m.hasG, m.redirected, m.splitChild, m.orderFrame,
				m.launchFrame, m.hitFrame, m.deadFrame, m.icpt, m.icptFrame, m.target, m.icptX, m.icptZ, m.health, m.aim, m.shot, m.engageable);
			o(m.sy, m.way, m.up);
			o(m.cap, m.shooters, m.more);
		}
	};
	MissileV7 old{Flying(1)};
	old.m.shooters = {5};
	Writer ow;
	WalkOut oa(ow);
	oa(old);
	Reader orr(ow.Bytes());
	Missile m;
	WalkIn oin(orr, 7);
	oin(m);
	KT1_CHECK(oin.Ok() && orr.AtEnd());
	KT1_CHECK(!m.Drawn() && m.ShotAtBy(5) && m.hitFrame == 80);
}
