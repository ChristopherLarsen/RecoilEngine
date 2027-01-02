/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Silo core cases (LUA-FREE S14): spc_silo.lua's sums, by hand from the Lua.

#include <algorithm>
#include <cmath>
#include <string>

#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Core/Silo/Hatch.h"
#include "Game/KT1/Core/Silo/Mandibles.h"
#include "Game/KT1/Core/Silo/SiloState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Silo;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::WalkIn;
using KT1::Core::Registry::WalkOut;
using KT1::Core::Registry::Writer;
float Sin(float a) { return std::sin(a); }   // review 4: the handed-in sine; the sim rule hands math::sin
}

KT1_CASE("SILO-FINAL-STEP", "reserve unsettled cost and debit only the remaining work of the final slot") {
	State state;
	auto& s = state.silos[7];
	s.serial = 42;
	s.prog = 0.625f;
	state.asks[1] = {7, 41, 2};   // retired instance, same unit id
	state.asks[2] = {7, 42, 4};
	KT1_CHECK(WorkFrames(s, 1, 4, state.PendingWork().at(42)) == 8);
	state.asks[3] = {7, 42, 8};
	KT1_CHECK(WorkFrames(s, 1, 4, state.PendingWork().at(42)) == 0);
	s.prog += 0.25f + 0.0625f;   // one partial grant
	KT1_CHECK(!FinishWork(s, 1) && WorkFrames(s, 1, 4, 0) == 16);
	s.prog += 1.0f / 16;
	KT1_CHECK(FinishWork(s, 1) && s.store == 1 && s.prog == 0);
	KT1_CHECK(!FinishWork(s, 1) && WorkFrames(s, 1, 4, 0) == 0);
	s.prog = 2.25f;   // settled batched work on resume
	KT1_CHECK(FinishWork(s, 4) && s.store == 3 && s.prog == 0.25f);
	KT1_CHECK(WorkFrames(s, 4, 0, 0) == 0);
}

KT1_CASE("SILO-DS38-FRIENDLY", "DS-000038: a band hits allied units only when the def's friendly flag is set; enemies always") {
	KT1_CHECK(Hits(true, true));
	KT1_CHECK(!Hits(false, true));
	KT1_CHECK(Hits(false, false));
	KT1_CHECK(Hits(true, false));
}

KT1_CASE("SILO-BANDS", "CMB-010 v6 R10: a zone without spread is one area hit; a spread one a ring per step, inner first in a step") {
	Def d;
	d.inner = {2.0f, 10.0f, 1, 0.0f};
	d.outer = {8.0f, 5.0f, 4, 2.0f};
	const std::vector<Band> b = Bands(d, 100, 10);
	KT1_CHECK(b.size() == 5);
	KT1_CHECK(b[0].inner && b[0].area && b[0].hi == 2.0f && b[0].at == 100);
	KT1_CHECK(!b[1].inner && b[1].area && b[1].lo == -1.0f && b[1].hi == 2.0f);
	KT1_CHECK(!b[2].area && b[2].at == 105 && b[2].lo == 2.0f && b[2].hi == 4.0f);
	KT1_CHECK(b[4].at == 115 && b[4].hi == 8.0f);
}

KT1_CASE("SILO-NUKE-INSTANT", "SPC-002 v3: no spread, each zone is one area hit at the hit frame, inner first") {
	Def d;
	d.inner = {3.77f, 70350.0f, 25, 0.0f};
	d.outer = {5.03f, 502.5f, 21, 0.0f};
	KT1_CHECK(!d.inner.Slow() && !d.outer.Slow());   // past the bubbles
	const std::vector<Band> b = Bands(d, 100, 10);
	KT1_CHECK(b.size() == 2);
	KT1_CHECK(b[0].inner && b[0].area && b[0].lo == -1.0f && b[0].hi == 3.77f && b[0].at == 100);
	KT1_CHECK(!b[1].inner && b[1].area && b[1].lo == -1.0f && b[1].hi == 5.03f && b[1].at == 100);
}

KT1_CASE("SILO-NUKE-SLOW", "SPC-002 v3: a spread zone is a centre disc then rings to its radius, inner before outer on a tie") {
	Def d;
	d.inner = {5.65f, 1005001.0f, 25, 12.06f};
	d.outer = {7.54f, 7537.5f, 21, 5.03f};
	KT1_CHECK(d.inner.Slow() && d.outer.Slow());     // met by the bubbles
	const std::vector<Band> b = Bands(d, 100, 10);
	KT1_CHECK(b.size() == 46);
	std::vector<Band> in, out;
	for (const Band& band : b) (band.inner ? in : out).push_back(band);
	KT1_CHECK(in.size() == 25 && out.size() == 21);
	KT1_CHECK(in.front().area && in.front().lo == -1.0f && in.front().at == 100 && std::fabs(in.front().hi - 0.226f) < EPS);
	KT1_CHECK(out.front().area && out.front().lo == -1.0f && out.front().at == 100);
	for (size_t i = 1; i < in.size(); ++i) KT1_CHECK(!in[i].area && in[i].lo == in[i - 1].hi);
	for (size_t i = 1; i < out.size(); ++i) KT1_CHECK(!out[i].area && out[i].lo == out[i - 1].hi);
	KT1_CHECK(in.back().at == 216 && std::fabs(in.back().hi - 5.65f) < EPS);
	KT1_CHECK(out.back().at == 148 && std::fabs(out.back().hi - 7.54f) < EPS);
	for (size_t i = 1; i < b.size(); ++i)
		KT1_CHECK(b[i - 1].at <= b[i].at && (b[i - 1].at != b[i].at || b[i - 1].inner || !b[i].inner));
}

KT1_CASE("SILO-NUKE-GATE", "SPC-002 v3: a zone without radius or damage, or with no radius, makes no bands and leaves the other zone") {
	Def d;
	d.outer = {5.03f, 502.5f, 21, 0.0f};
	const auto onlyOuter = [&d](const Zone& inner) {
		Def t = d;
		t.inner = inner;
		const std::vector<Band> b = Bands(t, 100, 10);
		return b.size() == 1 && !b[0].inner && b[0].area && b[0].hi == 5.03f && b[0].at == 100;
	};
	KT1_CHECK(onlyOuter({std::nullopt, 70350.0f, 25, 12.06f}));
	KT1_CHECK(onlyOuter({3.77f, std::nullopt, 25, 0.0f}));
	KT1_CHECK(onlyOuter({0.0f, 70350.0f, 25, 0.0f}));
	KT1_CHECK(onlyOuter({-1.0f, 70350.0f, 25, 0.0f}));
	Def e;
	e.inner = {3.77f, 70350.0f, 25, 0.0f};
	e.outer = {std::nullopt, 502.5f, 21, 5.03f};
	const std::vector<Band> b = Bands(e, 100, 10);
	KT1_CHECK(b.size() == 1 && b[0].inner && b[0].area && b[0].hi == 3.77f);
	KT1_CHECK(Bands(Def(), 100, 10).empty());
}

KT1_CASE("SILO-FLIGHT", "a missile's place is the straight line; an interceptor's time is its run-up and then its top speed") {
	Missile m;
	m.kind = 1;
	m.launchFrame = 10; m.hitFrame = 20;
	m.x = 100;
	float x, z;
	PositionAt(m, 15, 0.0f, 10.0f, 8.0f, Sin, x, z);
	KT1_CHECK(x == 50.0f && z == 0.0f);
	PositionAt(m, 5, 0.0f, 10.0f, 8.0f, Sin, x, z);
	KT1_CHECK(x == 0.0f);
	KT1_CHECK(ReachFrames(16, 0, 0, 2, 8, 10) == 10.0f);
	KT1_CHECK(Hittable(m, 13, 3) && !Hittable(m, 12, 3));
	m.redirected = true;
	KT1_CHECK(!Hittable(m, 13, 3));
}

KT1_CASE("SILO-REUSE", "07-003: pending events do not credit or follow a recycled unit id") {
	State s;
	Missile& m = s.all[5];
	m.owner = 5;
	m.team = 2;
	m.aim = Aim{6};
	m.target = 6;
	m.shot = Shot{5};
	m.engageable = {{5, 1}, {6, 2}};
	s.allIcpt[3].target = 5;  // a different ID space
	s.allIcpt[3].by = 5;
	s.waves.emplace_back().owner = 5;
	s.redirectReady[5] = 101;
	s.ReuseUnit(5);
	KT1_CHECK(m.owner == -1 && m.team == 2 && m.target == 6 && m.aim && m.shot && m.shot->by == -1);
	KT1_CHECK(s.allIcpt[3].by == -1 && s.allIcpt[3].target == 5 && s.waves.front().owner == -1);
	KT1_CHECK(s.redirectReady.empty() && m.engageable.size() == 1 && m.engageable.count(6) == 1);
	s.ReuseUnit(6);
	KT1_CHECK(m.target == -1 && !m.aim && m.engageable.empty());
}

KT1_CASE("SILO-PURGE", "an ended missile stays while an interceptor of the step before names it") {
	State s;
	s.all[1].dead = 2; s.all[1].deadFrame = 5;
	s.allIcpt[4].target = 1; s.allIcpt[4].result = 1; s.allIcpt[4].lastFrame = 5;
	s.Purge(5);
	KT1_CHECK(s.all.size() == 1 && s.allIcpt.size() == 1);
	s.Purge(6);
	KT1_CHECK(s.all.empty() && s.allIcpt.empty());
}

KT1_CASE("SILO-SAVE", "a save that reads back to the same bytes; a cut one is refused") {
	State s;
	s.defs.resize(3);
	s.defs[1].buildTime = 4.0f;
	s.silos[5].store = 2;
	s.all[1].aim = Aim{7, 0.5f, -0.5f};
	s.all[1].engageable[5] = 12;
	s.missiles = {1};
	s.waves.push_back({1, 2, 3, 1, 5, 0, {Band{9, true, false, 1, 2}}});
	Writer w;
	WalkOut a(w);
	a(s);
	Reader r(w.Bytes());
	State t;
	WalkIn in(r);
	in(t);
	KT1_CHECK(in.Ok() && r.AtEnd());
	Writer again;
	WalkOut b(again);
	b(t);
	KT1_CHECK(again.Bytes() == w.Bytes());
	const std::string half = w.Bytes().substr(0, w.Bytes().size() / 2);
	Reader cut(half);
	State u;
	WalkIn broken(cut);
	broken(u);
	KT1_CHECK(!broken.Ok());
}

KT1_CASE("SILO-SPLIT", "07-078: a tactical missile split at its midpoint leaves three children there for its target point, each with the def's projectile health (07-026)") {
	Def d;
	d.splitDamage = 10.5f;
	d.splitRadius = 0.11f;
	d.prjHealth = 2.05f;
	Missile p;
	p.kind = static_cast<int32_t>(Kind::Tactical);
	p.owner = 7; p.team = 3; p.ally = 2; p.def = 5;
	p.sx = 0; p.sz = 0; p.x = 800; p.z = 0;
	const std::vector<Missile> kids = SplitChildren(p, d, 100, 400, 0, 8, 10, 8);   // 400 elmos left: 50 MU at 8 MU/s, 63 steps at 10 fps
	KT1_CHECK(kids.size() == 3);
	for (const Missile& c : kids) {
		KT1_CHECK_EQ(c.sx, 400.0f);
		KT1_CHECK_EQ(c.sz, 0.0f);
		KT1_CHECK_EQ(c.x, 800.0f);
		KT1_CHECK_EQ(c.z, 0.0f);
		KT1_CHECK_EQ(c.dist, 50.0f);
		KT1_CHECK_EQ(c.launchFrame, 100);
		KT1_CHECK_EQ(c.hitFrame, 163);
		KT1_CHECK(c.splitChild);
		KT1_CHECK_EQ(c.owner, 7);
		KT1_CHECK_EQ(c.team, 3);
		KT1_CHECK_EQ(c.ally, 2);
		KT1_CHECK_EQ(c.def, 5);
		KT1_CHECK_EQ(c.kind, static_cast<int32_t>(Kind::Tactical));
		KT1_CHECK_EQ(c.target, -1);
		KT1_CHECK_EQ(c.health, 2.05f);
	}
	float x, z;
	PositionAt(kids[0], 100, 0.0f, 10.0f, 8.0f, Sin, x, z);
	KT1_CHECK(x == 400.0f && z == 0.0f);
	PositionAt(kids[0], 163, 0.0f, 10.0f, 8.0f, Sin, x, z);
	KT1_CHECK(x == 800.0f && z == 0.0f);
}

KT1_CASE("SILO-SPLIT-GATE", "07-078: a split child, a strategic parent and a def without split damage each leave no children") {
	Def d;
	d.splitDamage = 10.5f;
	d.splitRadius = 0.11f;
	Missile p;
	p.kind = static_cast<int32_t>(Kind::Tactical);
	p.x = 800; p.z = 0;
	Missile child = p;
	child.splitChild = true;
	KT1_CHECK(SplitChildren(child, d, 100, 400, 0, 8, 10, 8).empty());
	Missile strategic = p;
	strategic.kind = static_cast<int32_t>(Kind::Strategic);
	KT1_CHECK(SplitChildren(strategic, d, 100, 400, 0, 8, 10, 8).empty());
	KT1_CHECK(SplitChildren(p, Def(), 100, 400, 0, 8, 10, 8).empty());
	const std::vector<Missile> kids = SplitChildren(p, d, 100, 400, 0, 8, 10, 8);
	KT1_CHECK(kids.size() == 3);
	KT1_CHECK(SplitChildren(kids[0], d, 110, 600, 0, 8, 10, 8).empty());
}

KT1_CASE("SILO-HEALTH", "07-026 CMB-015 v1 R4: a tactical missile of health 2.05 survives a 1.05 defence hit with its shot cleared, and dies on the second; one of no health dies on the first") {
	Def d;
	d.prjHealth = 2.05f;
	d.abmDamage = 1.05f;
	Missile m;
	m.kind = static_cast<int32_t>(Kind::Tactical);
	m.health = d.prjHealth;
	m.shot = Shot{9, 0, 10, 0, 0, 0, 0, 5};
	KT1_CHECK(!DamageMissile(m, d.abmDamage, Dead::ShotDown));   // still flying, its shot spent
	KT1_CHECK(m.Alive() && !m.shot && m.health > 0);
	m.shot = Shot{9, 0, 40, 0, 0, 0, 0, 5};   // the defence fires at it again after its period
	KT1_CHECK(DamageMissile(m, d.abmDamage, Dead::ShotDown));
	KT1_CHECK(m.dead == static_cast<int32_t>(Dead::ShotDown) && !(m.health > 0));
	Missile bare;   // no prj_health: any hit destroys it
	bare.kind = static_cast<int32_t>(Kind::Tactical);
	KT1_CHECK(DamageMissile(bare, 0.52f, Dead::ShotDown) && bare.dead == static_cast<int32_t>(Dead::ShotDown));
}

KT1_CASE("SILO-DEAD-LAUNCH", "a launcher destroyed after its order and before its missile leaves launches nothing; one that has left flies on") {
	State s;
	const auto add = [&s](int32_t id, int32_t owner, int32_t leaves) -> Missile& {
		s.missiles.push_back(id);
		Missile& m = s.all[id];
		m.owner = owner;
		m.launchFrame = leaves;
		return m;
	};
	add(1, 5, 60);
	add(2, 6, 60);
	add(3, 5, 40);            // left at 40
	add(4, 5, 50);            // would leave this step
	add(5, 5, 50).splitChild = true;
	add(6, 5, 50).redirected = true;
	add(7, 5, 50).killAt = 90;   // drawn by a flare this step
	add(8, -1, 60);           // its launcher's id went to another unit
	s.LaunchersLost(49, [](int32_t) { return true; });
	KT1_CHECK(s.all[1].Alive() && s.all[4].Alive());
	s.LaunchersLost(50, [](int32_t unit) { return unit == 6; });
	const int32_t never = static_cast<int32_t>(Dead::NeverLeft);
	KT1_CHECK(s.all[1].dead == never && s.all[4].dead == never && s.all[8].dead == never);
	KT1_CHECK(s.all[2].Alive() && s.all[3].Alive() && s.all[5].Alive() && s.all[6].Alive() && s.all[7].Alive());
}

KT1_CASE("SILO-SHOOTER-CAP", "PARITY:engine DesiredShooterCap: a tactical missile takes as many shooters as its health, a strategic one 1 unless its data says 2; one of two shots spent leaves the other flying") {
	const int32_t tactical = static_cast<int32_t>(Kind::Tactical), strategic = static_cast<int32_t>(Kind::Strategic);
	Def d;
	KT1_CHECK(ShooterCap(d, tactical, 0) == 1 && ShooterCap(d, tactical, 1) == 1 && ShooterCap(d, tactical, 2) == 2 && ShooterCap(d, tactical, 4) == 4);
	KT1_CHECK_EQ(ShooterCap(d, strategic, 25000), 1);
	d.prjCap = 2;
	KT1_CHECK_EQ(ShooterCap(d, strategic, 60000), 2);
	Missile m;
	m.cap = 2;
	m.health = 2;
	m.shooters = {5};
	KT1_CHECK(m.HasPlace() && m.ShotAtBy(5) && !m.ShotAtBy(6));
	m.shooters.push_back(6);
	KT1_CHECK(!m.HasPlace());
	m.shot = Shot{5, 0, 10, 0, 0, 0, 0, 5};
	m.more = {Shot{6, 0, 10, 0, 0, 0, 0, 5}};
	KT1_CHECK(!DamageByMore(m, 0, 1) && m.more.empty() && m.shot && m.shot->by == 5);   // the drawn one flies on
	m.more = {Shot{6, 0, 20, 0, 0, 0, 0, 5}};
	KT1_CHECK(DamageByMore(m, 0, 1) && m.dead == static_cast<int32_t>(Dead::ShotDown) && m.shot->by == 6);
	State s;
	s.all[9].shooters = {5, 6};
	s.ShooterGone(5);
	KT1_CHECK((s.all[9].shooters == std::vector<int32_t>{6}));
}

KT1_CASE("SILO-TWO-INTERCEPTORS", "PARITY: the giant missile (cap 2, health 60000, projectiles.nx2 SIFExperimentalStrategicMissile01) takes two interceptors of 30000 at one time") {
	Missile m;
	m.kind = static_cast<int32_t>(Kind::Strategic);
	m.health = 60000;
	m.cap = 2;
	m.icpt = 1;
	m.shooters = {5};
	KT1_CHECK(Hittable(m, 100, 30));    // a second one may join
	m.icpt = 2;
	m.shooters = {5, 6};
	KT1_CHECK(!Hittable(m, 100, 30));   // a third may not
	KT1_CHECK(!DamageMissile(m, 30000, Dead::Intercepted) && m.Alive());
	KT1_CHECK(DamageMissile(m, 30000, Dead::Intercepted) && !m.Alive());
}

KT1_CASE("SILO-SHOT-KEEPS-DAMAGE", "a shot hits for what it was fired with when its defence is gone; one of an older save asks its defence") {
	KT1_CHECK_EQ(ShotDamage(30000, 0), 30000.0f);                       // fired, then the defence died
	KT1_CHECK_EQ(ShotDamage(UNKNOWN_DAMAGE, 30000), 30000.0f);          // a version 11 save
	KT1_CHECK_EQ(ShotDamage(0, 30000), 0.0f);
	State s;
	Missile m;
	m.shot = Shot{5};
	m.shot->damage = 2;
	s.all[1] = m;
	s.allIcpt[1].damage = 30000;
	Writer w;
	WalkOut a(w);
	a(s);
	Reader r(w.Bytes());
	WalkIn in(r, SAVE_VERSION);
	State back;
	in(back);
	KT1_CHECK(in.Ok() && back.all[1].shot && back.all[1].shot->damage == 2 && back.allIcpt[1].damage == 30000);
	back.ReuseUnit(5);
	KT1_CHECK(back.all[1].shot->by == -1 && back.all[1].shot->damage == 2);
}

KT1_CASE("SILO-SPLIT-EDGE", "07-078: split at the target the children hit at once; a split child saves and reads back") {
	Def d;
	d.splitDamage = 10.5f;
	d.splitRadius = 0.11f;
	Missile p;
	p.kind = static_cast<int32_t>(Kind::Tactical);
	p.x = 800; p.z = 0;
	const std::vector<Missile> kids = SplitChildren(p, d, 100, 800, 0, 8, 10, 8);
	KT1_CHECK(kids.size() == 3);
	for (const Missile& c : kids) {
		KT1_CHECK_EQ(c.launchFrame, 100);
		KT1_CHECK_EQ(c.hitFrame, c.launchFrame);
	}
	const std::vector<Missile> still = SplitChildren(p, d, 100, 400, 0, 0, 10, 8);
	KT1_CHECK(still.size() == 3);
	for (const Missile& c : still) KT1_CHECK_EQ(c.hitFrame, c.launchFrame);
	State s;
	s.defs.resize(2);
	s.defs[1] = d;
	s.all[9] = kids[0];
	s.missiles = {9};
	Writer w;
	WalkOut a(w);
	a(s);
	Reader r(w.Bytes());
	State t;
	WalkIn in(r);
	in(t);
	KT1_CHECK(in.Ok() && r.AtEnd());
	KT1_CHECK(t.all.at(9).splitChild);
	KT1_CHECK_EQ(t.all.at(9).hitFrame, 100);
	KT1_CHECK(t.defs[1].splitDamage && *t.defs[1].splitDamage == 10.5f);
	KT1_CHECK(t.defs[1].splitRadius && *t.defs[1].splitRadius == 0.11f);
	KT1_CHECK_EQ(SAVE_VERSION, 13u);
}

KT1_CASE("SILO-WEAVE", "07-018: a split child's weave decays 10.5, steps, ends 0.52 mu; a parent shrinks to 0.27x in its last 0.26 above 1.08 mu") {
	KT1_CHECK_EQ(WeaveAmp(0.0f, 1.0f, true, 0.0f), 10.5f);
	KT1_CHECK_EQ(WeaveAmp(0.9f, 1.0f, true, 4.2f), 10.5f);   // the hold; zigMu plays no part for a child
	KT1_CHECK_EQ(WeaveAmp(0.95f, 1.0f, true, 0.0f), 9.5f);   // the first step, at the hold's end
	KT1_CHECK_EQ(WeaveAmp(1.1f, 1.0f, true, 0.0f), 9.5f);
	KT1_CHECK_EQ(WeaveAmp(3.5f, 1.0f, true, 0.0f), 1.5f);    // the last step
	KT1_CHECK_EQ(WeaveAmp(4.0f, 1.0f, true, 0.0f), 0.52f);   // the end value, and it stays there
	KT1_CHECK_EQ(WeaveAmp(20.0f, 0.1f, true, 999.0f), 0.52f);
	KT1_CHECK_EQ(WeaveAmp(0.0f, 0.9f, false, 4.2f), 4.2f);
	KT1_CHECK(std::fabs(WeaveAmp(0.0f, 0.1f, false, 4.2f) - 4.2f * 0.27f) < 1e-6f);   // the last 26%: base * 0.27
	KT1_CHECK_EQ(WeaveAmp(0.0f, 0.1f, false, 1.04f), 1.04f);   // at/below the threshold: jitter only, no shrink
	KT1_CHECK_EQ(WeaveAmp(0.0f, 0.1f, false, 1.08f), 1.08f);
	KT1_CHECK_EQ(WeaveAmp(0.0f, 0.1f, false, 0.0f), 0.0f);
	Missile m;
	m.kind = static_cast<int32_t>(Kind::Tactical);
	m.def = 3;
	m.launchFrame = 0; m.hitFrame = 200;
	m.x = 8000;
	float x, z;
	PositionAt(m, 0, 4.2f, 10.0f, 8.0f, Sin, x, z);   // the straight line at launch and at the hit, weave or none
	KT1_CHECK(x == 0.0f && z == 0.0f);
	PositionAt(m, 200, 4.2f, 10.0f, 8.0f, Sin, x, z);
	KT1_CHECK(x == 8000.0f && z == 0.0f);
	float widest = 0;
	for (int32_t f = 1; f < 200; ++f) {
		PositionAt(m, f, 4.2f, 10.0f, 8.0f, Sin, x, z);
		widest = std::max(widest, std::fabs(z));
	}
	KT1_CHECK(widest > 1.0f && widest <= 4.2f * 8.0f + 1e-3f);   // woven between, never past its amplitude in elmos
	Missile c = m;
	c.splitChild = true;
	c.launchFrame = 100; c.hitFrame = 300;
	c.sx = 400; c.x = 800;
	PositionAt(c, 100, 0.0f, 10.0f, 8.0f, Sin, x, z);
	KT1_CHECK(x == 400.0f && z == 0.0f);
	PositionAt(c, 300, 0.0f, 10.0f, 8.0f, Sin, x, z);
	KT1_CHECK(x == 800.0f && z == 0.0f);
	widest = 0;
	for (int32_t f = 101; f < 300; ++f) {
		PositionAt(c, f, 0.0f, 10.0f, 8.0f, Sin, x, z);
		widest = std::max(widest, std::fabs(z));
	}
	KT1_CHECK(widest > 1.0f && widest <= 10.5f * 8.0f + 1e-3f);   // a child's decaying weave, with no zigMu of its own
}

KT1_CASE("SILO-LEAD", "07-018 review 2: Lead predicts the woven place at the meeting frame, not today's weave carried forward") {
	Missile m;
	m.kind = static_cast<int32_t>(Kind::Tactical);
	m.def = 3;
	m.launchFrame = 0; m.hitFrame = 200;
	m.x = 8000;
	Icpt i;
	i.x = 4000; i.z = 3000; i.speed = 37;
	float x, z;
	Lead(m, i, 50, 0.0f, 50.0f, 8.0f, 10.0f, 4.2f, Sin, x, z);
	int32_t found = -1;   // exactly PositionAt at some frame after now, the meeting frame Lead settled on
	for (int32_t f = 50; f <= 200 && found < 0; ++f) {
		float px, pz;
		PositionAt(m, f, 4.2f, 10.0f, 8.0f, Sin, px, pz);
		if (px == x && pz == z) found = f;
	}
	KT1_CHECK(found > 50);
	Icpt at;
	at.x = 8000; at.z = 0; at.speed = 50;   // an interceptor standing on the target: the meeting is the hit point itself
	Lead(m, at, 50, 0.0f, 50.0f, 8.0f, 10.0f, 4.2f, Sin, x, z);
	KT1_CHECK(x == 8000.0f && z == 0.0f);
}

KT1_CASE("SILO-REDIRECT-BACK", "07-003: a tactical missile turned within range flies back to its launcher's point, keeping owner, team, ally, def and kind") {
	Def rd;
	rd.redirectRange = 14.5f;
	rd.redirectTactical = true;
	Missile m;
	m.kind = static_cast<int32_t>(Kind::Tactical);
	m.owner = 7; m.team = 3; m.ally = 2; m.def = 5;
	m.sx = 0; m.sz = 0; m.x = 800; m.z = 0;
	m.launchFrame = 0; m.hitFrame = 200; m.target = 9;
	KT1_CHECK(RedirectBack(m, rd, 100, 400, 0, 410, 0, 0, 0, 8, 10, 8));   // 400 elmos back: 50 MU at 8 MU/s, 63 steps at 10 fps
	KT1_CHECK_EQ(m.sx, 400.0f);
	KT1_CHECK_EQ(m.sz, 0.0f);
	KT1_CHECK_EQ(m.x, 0.0f);
	KT1_CHECK_EQ(m.z, 0.0f);
	KT1_CHECK_EQ(m.dist, 50.0f);
	KT1_CHECK_EQ(m.launchFrame, 100);
	KT1_CHECK_EQ(m.hitFrame, 163);
	KT1_CHECK(m.redirected);
	KT1_CHECK_EQ(m.target, -1);
	KT1_CHECK_EQ(m.owner, 7);
	KT1_CHECK_EQ(m.team, 3);
	KT1_CHECK_EQ(m.ally, 2);
	KT1_CHECK_EQ(m.def, 5);
	KT1_CHECK_EQ(m.kind, static_cast<int32_t>(Kind::Tactical));
	float x, z;
	PositionAt(m, 100, 0.0f, 10.0f, 8.0f, Sin, x, z);
	KT1_CHECK(x == 400.0f && z == 0.0f);
	PositionAt(m, 163, 0.0f, 10.0f, 8.0f, Sin, x, z);
	KT1_CHECK(x == 0.0f && z == 0.0f);
}

KT1_CASE("SILO-REDIRECT-ORPHAN", "SPC-011 v3 H: a turned missile with no launcher left dies when its climb of a second ends; with one it flies on") {
	Def rd;
	rd.redirectRange = 14.5f;
	rd.redirectTactical = true;
	const int32_t climb = Frames(REDIRECT_CLIMB_S, 10.0f);
	KT1_CHECK_EQ(climb, 10);
	Missile m;
	m.kind = static_cast<int32_t>(Kind::Tactical);
	m.sx = 0; m.sz = 0; m.x = 800; m.z = 0;
	m.launchFrame = 0; m.hitFrame = 200;
	KT1_CHECK(!Orphaned(m, climb, climb, false));            // never turned: a missile outlives its launcher
	KT1_CHECK(RedirectBack(m, rd, 100, 400, 0, 410, 0, 376, 0, 8, 10, 8, climb + 1));   // 3 MU back, 4 steps by its speed
	KT1_CHECK_EQ(m.hitFrame, 111);                           // but not before the climb is over
	KT1_CHECK(!Orphaned(m, 100, climb, false) && !Orphaned(m, 109, climb, false));
	KT1_CHECK(Orphaned(m, 110, climb, false) && !Orphaned(m, 110, climb, true));
	KT1_CHECK(!Orphaned(m, 111, climb, false));              // aimed by then: a launcher lost later changes nothing
	m.dead = static_cast<int32_t>(Dead::Hit);
	KT1_CHECK(!Orphaned(m, 110, climb, false));
}

KT1_CASE("SILO-REDIRECT-GATE", "07-003: an already redirected missile, a kind the redirector does not take and a turn outside its range each stay unchanged; speed 0 hits at once") {
	Def rd;
	rd.redirectRange = 14.5f;
	rd.redirectTactical = true;
	rd.redirectStrategic = false;
	Missile done;
	done.kind = static_cast<int32_t>(Kind::Tactical);
	done.sx = 0; done.sz = 0; done.x = 800; done.z = 0;
	done.launchFrame = 0; done.hitFrame = 200; done.target = 9; done.redirected = true;
	KT1_CHECK(!RedirectBack(done, rd, 100, 400, 0, 410, 0, 0, 0, 8, 10, 8));
	KT1_CHECK_EQ(done.sx, 0.0f);
	KT1_CHECK_EQ(done.x, 800.0f);
	KT1_CHECK_EQ(done.launchFrame, 0);
	KT1_CHECK_EQ(done.hitFrame, 200);
	KT1_CHECK_EQ(done.target, 9);
	KT1_CHECK(done.redirected);
	Missile strategic;
	strategic.kind = static_cast<int32_t>(Kind::Strategic);
	strategic.sx = 0; strategic.sz = 0; strategic.x = 800; strategic.z = 0;
	strategic.launchFrame = 0; strategic.hitFrame = 200; strategic.target = 9;
	KT1_CHECK(!RedirectBack(strategic, rd, 100, 400, 0, 410, 0, 0, 0, 8, 10, 8));
	KT1_CHECK_EQ(strategic.sx, 0.0f);
	KT1_CHECK_EQ(strategic.x, 800.0f);
	KT1_CHECK_EQ(strategic.launchFrame, 0);
	KT1_CHECK_EQ(strategic.hitFrame, 200);
	KT1_CHECK_EQ(strategic.target, 9);
	KT1_CHECK(!strategic.redirected);
	Missile far;
	far.kind = static_cast<int32_t>(Kind::Tactical);
	far.sx = 0; far.sz = 0; far.x = 800; far.z = 0;
	far.launchFrame = 0; far.hitFrame = 200; far.target = 9;
	KT1_CHECK(!RedirectBack(far, rd, 100, 600, 0, 410, 0, 0, 0, 8, 10, 8));   // 190 elmos: 23.75 MU, beyond 14.5
	KT1_CHECK_EQ(far.sx, 0.0f);
	KT1_CHECK_EQ(far.x, 800.0f);
	KT1_CHECK_EQ(far.launchFrame, 0);
	KT1_CHECK_EQ(far.hitFrame, 200);
	KT1_CHECK_EQ(far.target, 9);
	KT1_CHECK(!far.redirected);
	Missile still;
	still.kind = static_cast<int32_t>(Kind::Tactical);
	still.sx = 0; still.sz = 0; still.x = 800; still.z = 0;
	still.launchFrame = 0; still.hitFrame = 200; still.target = 9;
	KT1_CHECK(RedirectBack(still, rd, 100, 400, 0, 410, 0, 0, 0, 0, 10, 8));
	KT1_CHECK_EQ(still.sx, 400.0f);
	KT1_CHECK_EQ(still.x, 0.0f);
	KT1_CHECK_EQ(still.launchFrame, 100);
	KT1_CHECK_EQ(still.hitFrame, 100);
	KT1_CHECK(still.redirected);
}

KT1_CASE("SILO-REDIRECT-SAVE", "07-003: a redirected missile saves and reads back byte for byte") {
	Def rd;
	rd.redirectRange = 14.5f;
	rd.redirectPeriod = 1.05f;
	rd.redirectTactical = true;
	Missile m;
	m.kind = static_cast<int32_t>(Kind::Tactical);
	m.owner = 7; m.team = 3; m.ally = 2; m.def = 5;
	m.sx = 0; m.sz = 0; m.x = 800; m.z = 0;
	m.launchFrame = 0; m.hitFrame = 200; m.target = 9;
	KT1_CHECK(RedirectBack(m, rd, 100, 400, 0, 410, 0, 0, 0, 8, 10, 8));
	State s;
	s.defs.resize(2);
	s.defs[1] = rd;
	s.all[9] = m;
	s.missiles = {9};
	Writer w;
	WalkOut a(w);
	a(s);
	Reader r(w.Bytes());
	State t;
	WalkIn in(r);
	in(t);
	KT1_CHECK(in.Ok() && r.AtEnd());
	KT1_CHECK(t.all.at(9).redirected);
	KT1_CHECK_EQ(t.all.at(9).sx, 400.0f);
	KT1_CHECK_EQ(t.all.at(9).sz, 0.0f);
	KT1_CHECK_EQ(t.all.at(9).x, 0.0f);
	KT1_CHECK_EQ(t.all.at(9).z, 0.0f);
	KT1_CHECK_EQ(t.all.at(9).dist, 50.0f);
	KT1_CHECK_EQ(t.all.at(9).launchFrame, 100);
	KT1_CHECK_EQ(t.all.at(9).hitFrame, 163);
	KT1_CHECK_EQ(t.all.at(9).target, -1);
	KT1_CHECK_EQ(t.all.at(9).owner, 7);
	KT1_CHECK_EQ(t.all.at(9).def, 5);
	Writer again;
	WalkOut b(again);
	b(t);
	KT1_CHECK(again.Bytes() == w.Bytes());
	KT1_CHECK_EQ(SAVE_VERSION, 13u);
}

KT1_CASE("SILO-ORDER-CAPABILITIES", "06-045/17-215: manual orders match their button, Stop drops queued timing and the missile in progress, keeps the stock") {
	Def d;
	d.silo = true;
	d.kind = static_cast<int32_t>(Kind::Strategic);
	KT1_CHECK(!ManualKind(d));
	d.manual = true;
	KT1_CHECK(ManualKind(d) == Kind::Strategic);
	d.kind = static_cast<int32_t>(Kind::Tactical);
	KT1_CHECK(ManualKind(d) == Kind::Tactical);
	d.kind = static_cast<int32_t>(Kind::Interceptor);
	KT1_CHECK(!ManualKind(d));
	State s;
	s.silos[3].store = 1;
	s.silos[3].prog = 0.625f;
	s.queuedAt[3] = {12, 230};
	KT1_CHECK(s.Stop(3) && !s.Stop(4));
	KT1_CHECK(!s.silos.at(3).automatic && !s.queuedAt.contains(3));
	KT1_CHECK(s.silos.at(3).store == 1 && s.silos.at(3).prog == 0.0f);
	s.silos.at(3).queued = 2;
	KT1_CHECK(s.Stop(3) && s.silos.at(3).queued == 0);
}

KT1_CASE("SILO-DIVE-KEEPS", "a change of depth clears a submarine's orders, the launch waiting behind them too, and leaves its missiles alone") {
	State s;
	s.silos[3].automatic = true;
	s.silos[3].store = 1;
	s.silos[3].queued = 2;
	s.silos[3].prog = 0.625f;
	s.queuedAt[3] = {12, 230};
	KT1_CHECK(s.Stop(3, true) && !s.Stop(4, true));
	KT1_CHECK(!s.queuedAt.contains(3));
	KT1_CHECK(s.silos.at(3).automatic && s.silos.at(3).queued == 2);
	KT1_CHECK(s.silos.at(3).store == 1 && s.silos.at(3).prog == 0.625f);
	KT1_CHECK(s.Stop(3) && !s.silos.at(3).automatic && s.silos.at(3).prog == 0.0f);   // the player's Stop still ends them
}

KT1_CASE("SILO-QUEUE-ONE", "UI-SCAN ORD-025: a queued missile is built with auto build off, one for each order, never past a full silo") {
	SiloUnit s;
	s.automatic = false;
	KT1_CHECK(!Building(s) && Limit(s, 3) == 0.0f);
	BuildOrder(s, 3, {BUILD_QUEUE_ONE});
	KT1_CHECK(!s.automatic && s.queued == 1 && Building(s) && Limit(s, 3) == 1.0f);
	s.prog = 1.25f;   // the work past the queued missile is dropped
	KT1_CHECK(FinishWork(s, Limit(s, 3)));
	KT1_CHECK(s.store == 1 && s.queued == 0 && s.prog == 0.0f && !Building(s));
	KT1_CHECK(QueueOne(s, 3) && QueueOne(s, 3) && !QueueOne(s, 3) && s.queued == 2);
	BuildOrder(s, 3, {1.0f});
	KT1_CHECK(s.automatic && s.queued == 2 && Limit(s, 3) == 3.0f);
	s.prog = 1.0f;
	KT1_CHECK(FinishWork(s, Limit(s, 3)) && s.store == 2 && s.queued == 1);
	BuildOrder(s, 3, {0.0f});
	KT1_CHECK(!s.automatic && s.queued == 1 && Limit(s, 3) == 3.0f);
	BuildOrder(s, 3, {});
	KT1_CHECK(s.automatic);
	SiloUnit busy;   // auto build with a missile in progress: that one is the queue's first
	busy.prog = 0.5f;
	KT1_CHECK(QueueOne(busy, 3) && busy.queued == 2);
	Writer w;
	WalkOut a(w);
	a(busy);
	Reader r(w.Bytes());
	SiloUnit t;
	WalkIn in(r, SAVE_VERSION);
	in(t);
	KT1_CHECK(in.Ok() && r.AtEnd() && t.queued == 2 && t.prog == 0.5f);
}

KT1_CASE("SILO-FIRE-AT", "11-100 (PARITY:faf-re CUnitFireAtTask): too close backs off, too far closes, empty waits for a round, a fixed launcher gives up") {
	KT1_CHECK(FireAtStep(50, 10, 100, false, true, true) == FireAt::Fire);
	KT1_CHECK(FireAtStep(5, 10, 100, true, true, true) == FireAt::BackOff);
	KT1_CHECK(FireAtStep(5, 10, 100, false, true, true) == FireAt::Fail);
	KT1_CHECK(FireAtStep(150, 10, 100, true, true, true) == FireAt::Close);
	KT1_CHECK(FireAtStep(150, 10, 100, false, true, true) == FireAt::Fail);
	KT1_CHECK(FireAtStep(50, 10, 100, false, false, true) == FireAt::Wait);
	KT1_CHECK(FireAtStep(50, 10, 100, true, false, false) == FireAt::Fail);
	KT1_CHECK(FireAtStep(100, 10, 100, false, true, true) == FireAt::Fire);   // the band's edge counts
	float x = 0, z = 0;
	BackOffPoint(3, 4, 0, 0, 10, x, z);   // away from the target through the launcher, to 1.1 x rmin
	KT1_CHECK(std::fabs(x - 6.6f) < 1e-4f && std::fabs(z - 8.8f) < 1e-4f);
	BackOffPoint(0, 0, 0, 0, 10, x, z);
	KT1_CHECK(std::fabs(x - 11.0f) < 1e-4f && z == 0.0f);
}

KT1_CASE("SILO-BLAST-SPHERE", "DS-000159: a missile's blast is a sphere at the burst, so aircraft high over it are not hit") {
	const auto gap = [](float across, float up, float size) { return std::max(0.0f, std::sqrt(across * across + up * up) - size); };
	KT1_CHECK(InBlast(gap(0, 0, 1), -1, 2));          // tactical, radius 2: the unit under it
	KT1_CHECK(InBlast(gap(2.5f, 0, 1), -1, 2));       // its body reaches in though its centre does not
	KT1_CHECK(!InBlast(gap(3.5f, 0, 1), -1, 2));
	KT1_CHECK(!InBlast(gap(0.125f, 16, 1), -1, 2));   // an aircraft 128 elmos up, almost overhead
	KT1_CHECK(InBlast(gap(0, 2, 1), -1, 2));          // a low one
	KT1_CHECK(InBlast(gap(20, 16, 1), -1, 40));       // strategic, radius 40
	KT1_CHECK(!InBlast(gap(39, 16, 1), -1, 40));
	KT1_CHECK(InBlast(2, -1, 2) && !InBlast(2, 2, 4) && InBlast(4, 2, 4));   // the edge is inside, once over a spreading zone's bands
	KT1_CHECK(BurstHeight(50) == 50 && BurstHeight(-200) == 0);   // over water it bursts at the surface
}

KT1_CASE("SILO-IMPACT-WEAPON", "DS-000217: a missile's impact is told as its own weapon's, so stuns keyed by that weapon and tree felling hear it") {
	constexpr int32_t TACTICAL = static_cast<int32_t>(Kind::Tactical), STRATEGIC = static_cast<int32_t>(Kind::Strategic);
	const WeaponKind gun{}, rocket{false, true}, nuke{true, false};
	KT1_CHECK_EQ(MissileWeapon({rocket}, TACTICAL), 0);
	KT1_CHECK_EQ(MissileWeapon({gun, gun, gun, rocket}, TACTICAL), 3);    // the deputy: not its gun
	KT1_CHECK_EQ(MissileWeapon({rocket, gun, nuke}, STRATEGIC), 2);       // the strike sub: not its cruise missiles
	KT1_CHECK_EQ(MissileWeapon({nuke}, STRATEGIC), 0);
	KT1_CHECK_EQ(MissileWeapon({gun}, TACTICAL), -1);                     // none: nothing is told
	KT1_CHECK_EQ(MissileWeapon({}, STRATEGIC), -1);
	KT1_CHECK_EQ(MissileWeapon({rocket, nuke}, static_cast<int32_t>(Kind::Interceptor)), -1);
	KT1_CHECK_EQ(Def{}.weaponDef, -1);
}

KT1_CASE("SILO-HOLDFIRE", "06-032: a launcher on hold fire keeps a ready launch; other steps and free fire go on") {
	KT1_CHECK(HoldsLaunch(FireAt::Fire, true));
	KT1_CHECK(!HoldsLaunch(FireAt::Fire, false));
	KT1_CHECK(!HoldsLaunch(FireAt::Close, true));
	KT1_CHECK(!HoldsLaunch(FireAt::Wait, true));
	KT1_CHECK(!HoldsLaunch(FireAt::Fail, true));
}

KT1_CASE("SILO-AUTO-START", "a new silo takes its starting stock and auto build from its def; the strategic subs start with auto off") {
	Def d;
	d.start = 2;
	SiloUnit s = NewSilo(d, 7, 3);
	KT1_CHECK(s.automatic && s.store == 2.0f && s.def == 7 && s.serial == 3 && s.prog == 0.0f);
	d.autoStart = false;
	KT1_CHECK(!NewSilo(d, 7, 4).automatic);
}

KT1_RATE_CASE("SILO-MANDIBLES", "R3 seals at rest, clears before launch and shuts after departure") {
	const float fps = testCase.StepsPerSecond();
	State state;
	state.values.tacticalDelay = 3.6f;   // DESIGN: played roster delay
	state.defs.resize(2);
	const auto pose = [&](float t) { return MandibleDegrees(state, 7, Frames(t, fps), fps); };
	state.silos[7].store = 1;
	KT1_CHECK(pose(0) == 80);
	Missile& m = state.all[1];
	m.kind = static_cast<int32_t>(Kind::Tactical);
	m.owner = 7;
	m.def = 1;
	m.launchFrame = Frames(state.values.tacticalDelay, fps);
	KT1_CHECK(pose(0) == 80);
	KT1_CHECK(pose(2.8f) == 40);
	KT1_CHECK(pose(3.4f) == 0 && pose(3.6f) == 0 && pose(4.0f) == 0);
	KT1_CHECK(pose(4.6f) == 40 && pose(5.2f) == 80);
	m.redirected = true;
	m.launchFrame = Frames(6, fps);
	KT1_CHECK(pose(4.6f) == 40 && pose(6) == 80);
	Missile& next = state.all[2];
	next = m;
	next.redirected = false;
	next.orderFrame = Frames(1, fps);
	next.launchFrame = Frames(4.6f, fps);
	KT1_CHECK(pose(3.6f) == 0 && pose(4.6f) == 0);
	next.splitChild = true;
	KT1_CHECK(pose(4.6f) == 40);
	next.splitChild = false;
	next.dead = static_cast<int32_t>(Dead::ShotDown);
	next.deadFrame = next.launchFrame;
	state.Purge(next.deadFrame + 1);
	KT1_CHECK(pose(4.7f) > 40 && pose(5.2f) == 80);
	state.ReuseUnit(7);
	KT1_CHECK(pose(3.6f) == 80);
}

KT1_RATE_CASE("SILO-HATCH-LAUNCH", "a silo door opens at the launch order, holds for its own time after the missile leaves, then shuts") {
	const float fps = testCase.StepsPerSecond();
	State state;
	state.values.tacticalDelay = 3.0f;
	state.values.strategicDelay = 5.0f;
	state.defs.resize(2);
	const auto open = [&](float t, float hold) { return HatchOpen(state, 7, Frames(t, fps), hold, fps); };
	KT1_CHECK(!open(1, 0));   // a stored missile alone keeps it shut
	Missile& m = state.all[1];
	m.kind = static_cast<int32_t>(Kind::Strategic);
	m.owner = 7;
	m.def = 1;
	m.orderFrame = Frames(1, fps);
	m.launchFrame = Frames(6, fps);
	KT1_CHECK(!open(0.5f, 0) && open(1, 0) && open(6, 0));
	KT1_CHECK(open(8.5f, 0) && !open(9, 0));            // the shared 3 s hold
	KT1_CHECK(open(22.5f, 17) && !open(23, 17));        // the unit's own hold
	KT1_CHECK(!HatchOpen(state, 8, Frames(2, fps), 0, fps));   // another silo stays shut
	m.redirected = true;                                // turned back in flight: launchFrame moves, the door does not
	m.launchFrame = Frames(20, fps);
	KT1_CHECK(open(8.5f, 0) && !open(9, 0) && !open(20, 0));
	m.redirected = false;
	m.splitChild = true;
	KT1_CHECK(!open(20, 0));
}

KT1_RATE_CASE("SILO-HATCH-TUBE", "only the hatch over the tube a missile leaves from opens, for that launcher alone") {
	const float fps = testCase.StepsPerSecond();
	State state;
	state.defs.resize(2);
	state.defs[1].weaponDef = 40;
	Missile& m = state.all[1];
	m.kind = static_cast<int32_t>(Kind::Strategic);
	m.owner = 7;
	m.def = 1;
	m.tube = 3;
	m.orderFrame = Frames(1, fps);
	m.launchFrame = Frames(6, fps);
	const auto open = [&](float t, int tube, int weapon = 40) { return TubeOpen(state, 7, weapon, tube, 2, Frames(t, fps), 1.0f, fps); };
	KT1_CHECK(!open(0.5f, 1) && open(1, 1) && open(6.5f, 1) && !open(7, 1));
	KT1_CHECK(!open(2, 0) && !open(2, 1, 41) && !TubeOpen(state, 7, 40, 0, 0, Frames(2, fps), 1.0f, fps));
}

KT1_CASE("SILO-TWO-NUKES", "SPC-003 v3 R1 (PARITY: one interceptor per strategic missile): a claimed or ended missile is not engaged again; a second missile in flight stays engageable") {
	Missile a, b;
	a.kind = b.kind = static_cast<int32_t>(Kind::Strategic);
	a.launchFrame = b.launchFrame = 0;
	a.health = b.health = 25000;
	KT1_CHECK(Hittable(a, 100, 30));
	KT1_CHECK(!Hittable(a, 20, 30));                       // not yet engageable
	a.icpt = 1;                                            // the one stored interceptor flies at a
	KT1_CHECK(!Hittable(a, 100, 30));
	KT1_CHECK(Hittable(b, 100, 30));                       // b waits for a defence with a round and a ready launcher
	KT1_CHECK(DamageMissile(a, 30000, Dead::Intercepted)); // the hit ends a: no blast (dead, not hit)
	KT1_CHECK(!a.Alive());
	KT1_CHECK(!Hittable(a, 101, 30));
}

// the 1226 and 1227 releases' record (version 5), field by field: no flight of its own in a def or a missile
namespace {
struct DefV5 {
	Def d;
	template<class A> void Walk(A& a) {
		a(d.silo, d.kind, d.max, d.start, d.manual, d.mobile, d.friendly, d.rmin, d.rmax, d.damage, d.radius, d.work, d.mass, d.energy, d.rate, d.firePeriod,
			d.inner, d.outer, d.buildTime, d.charge, d.icpt, d.redirectRange, d.redirectPeriod, d.redirectOffset, d.redirectTactical, d.redirectStrategic,
			d.abmRange, d.abmPeriod, d.abmSpeed, d.abmDamage, d.prjHealth, d.splitDamage, d.splitRadius, d.zigMu, d.autoStart, d.weaponDef);
	}
};
struct MissileV5 {
	Missile m;
	template<class A> void Walk(A& a) {
		a(m.kind, m.dead, m.owner, m.team, m.ally, m.def, m.x, m.y, m.z, m.sx, m.sz, m.dist, m.gx, m.gz, m.hasG, m.redirected, m.splitChild, m.orderFrame,
			m.launchFrame, m.hitFrame, m.deadFrame, m.icpt, m.icptFrame, m.target, m.icptX, m.icptZ, m.health, m.aim, m.shot, m.engageable);
	}
};
struct UnitV5 {
	SiloUnit u;
	template<class A> void Walk(A& a) { a(u.store, u.prog, u.automatic, u.def, u.readyAt, u.serial); }
};
struct StateV5 {
	State s;
	std::map<int32_t, UnitV5> silos;
	std::vector<DefV5> defs;
	std::map<int32_t, MissileV5> all;
	template<class A> void Walk(A& a) {
		a(defs, s.values, silos, s.queuedAt, all, s.missiles, s.allIcpt, s.interceptors, s.waves, s.redirectReady, s.asks, s.nextMissile, s.nextIcpt,
			s.nextAsk, s.nextSerial);
	}
};
}

KT1_CASE("SILO-CLOSEST", "PARITY (faf-re ai/CAiAttackerImpl.cpp:1645-1651): an interceptor goes to the closest missile in reach, not to the first that came into reach") {
	Closest pick;
	KT1_CHECK(pick.id == 0);
	pick.Offer(3, 80);
	pick.Offer(5, 40);
	pick.Offer(7, 60);
	pick.Offer(8, 40);                                     // as near as 5, offered later
	KT1_CHECK(pick.id == 5 && pick.dist == 40);
}

KT1_CASE("SILO-SAVE-V5", "a version 5 record loads whole: its missile in the air flies on along the straight line") {
	StateV5 old;
	old.defs.resize(3);
	old.defs[1].d.silo = true;
	old.defs[1].d.weaponDef = 17;
	old.defs[2].d.max = 4;
	Missile& m = old.all[9].m;
	m.owner = 7; m.def = 1; m.x = 800; m.launchFrame = 100; m.hitFrame = 300;
	m.engageable[3] = 120;
	old.all[10].m.owner = 8;
	old.s.missiles = {9, 10};
	old.silos[7].u = NewSilo(old.defs[1].d, 1, 4);
	old.s.nextSerial = 5;
	Writer w;
	WalkOut a(w);
	a(old);
	Reader r(w.Bytes());
	State t;
	WalkIn in(r, MIN_SAVE_VERSION);
	in(t);
	KT1_CHECK(in.Ok() && r.AtEnd());
	KT1_CHECK(t.defs.size() == 3 && t.defs[1].weaponDef == 17 && t.defs[2].max == 4 && !t.defs[1].flight.Set());
	KT1_CHECK(t.all.at(9).engageable.at(3) == 120 && t.all.at(9).hitFrame == 300 && t.all.at(10).owner == 8);
	KT1_CHECK(t.all.at(9).way.empty() && t.all.at(9).up.empty());
	KT1_CHECK(t.silos.at(7).serial == 4 && t.silos.at(7).queued == 0 && t.nextSerial == 5);
	Writer now;
	WalkOut b(now);
	b(t);
	Reader again(now.Bytes());
	State u;
	WalkIn newest(again, SAVE_VERSION);
	newest(u);
	KT1_CHECK(newest.Ok() && again.AtEnd() && u.all.at(9).hitFrame == 300);
}

KT1_CASE("SILO-AIM-SPREAD", "a missile aims within its own weapon's share of the target's size, else within the common one (lua/sim/Projectile.lua:182; AIFMissileTactical01_proj.bp:48 has 0.5); it is saved") {
	State s;
	s.values.spread = 0.8f;
	s.defs.resize(2);
	s.defs[1].aimSpread = 0.5f;
	KT1_CHECK_EQ(s.values.SpreadOf(s.defs[0]), 0.8f);
	KT1_CHECK_EQ(s.values.SpreadOf(s.defs[1]), 0.5f);
	Writer w;
	WalkOut a(w);
	a(s);
	Reader r(w.Bytes());
	State t;
	WalkIn in(r, SAVE_VERSION);
	in(t);
	KT1_CHECK(in.Ok() && r.AtEnd());
	KT1_CHECK(!t.defs[0].aimSpread && t.defs[1].aimSpread == 0.5f);
}

KT1_CASE("SILO-UPGRADE-FITTED", "CMD-008 v6: the last upgrade weapon switched on gives the silo; the nuke after the tactical missile replaces it") {
	KT1_CHECK(FittedSilo({}) == -1);
	KT1_CHECK(FittedSilo({{true, -1}, {false, 40}, {false, 41}}) == -1);
	KT1_CHECK(FittedSilo({{true, -1}, {true, 40}, {false, 41}}) == 40);
	KT1_CHECK(FittedSilo({{true, -1}, {true, 40}, {true, 41}}) == 41);
}

KT1_CASE("SILO-UPGRADE-TIME", "original CAiSiloBuildImpl.cpp:673-678: missile build time over the unit's build rate; no tactical time factor") {
	Def d;
	d.kind = static_cast<int32_t>(Kind::Tactical);
	d.work = 700;
	KT1_CHECK(BuildSeconds(d, 10, true, 2.0f) == 70);
	KT1_CHECK(BuildSeconds(d, 100, true, 2.0f) == 7);   // with the tier 3 engineering suite
	KT1_CHECK(BuildSeconds(d, 10, false, 2.0f) == 140);
	d.buildTime = 9.0f;
	KT1_CHECK(BuildSeconds(d, 10, false, 2.0f) == 9);
}
