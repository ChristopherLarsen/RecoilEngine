/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// M001 draw trial. Rate checks use the live movement recipe and a 48 elmo/s heading.

#include "Game/KT1/Core/FxEvents/FxDefsPlan.h"
#include "Game/KT1/Test/UnitFx/UnitFxTestRig.h"

using namespace UnitFxTest;

namespace {

Fx::UnitDefFx Ship(const char* model, const char* desc = "a_class=light_ship;a_loco=wake") {
	Fx::FxEventsConfig config;
	Fx::FxFacts facts;
	Fx::FxDefsPlan plan(config, facts, {}, {});
	Fx::FxUnitFacts ship;
	ship.canMove = true;
	ship.params = {{"art_model", model}, {"pm_desc", desc}};
	return plan.SampleUnit(ship);
}

void Water(Rig& rig, int capacity = 16) {
	KT1::FxDraw::ParticlePoolConfig cfg;
	cfg.max = capacity;
	KT1::FxDraw::InitPool(PoolIn(rig.s, Pool::MoveBow), cfg);
	cfg.max = 32;
	KT1::FxDraw::InitPool(PoolIn(rig.s, Pool::MoveFoam), cfg);
	auto& m = rig.config.move;
	m.foam.every_s = 0.1f;
	m.foam.life = 3.5f;
	m.bow.every_s = 0.2f;
	m.bow.life = 5.0f;
	m.bow.size0 = 4;
	m.bow.size1 = 22;
	m.bow.alpha = 0.16f;
	rig.scene.groundY = -30;
}

void Sail(Seen& ship, int hz) {
	ship.def = Ship("t1_nav_frig_a");
	ship.view.radius = 15;
	ship.view.groundY = -30;
	ship.view.pos = {100, 0, 20};
	ship.sample.front = {1, 0, 0};
	ship.sample.vel = {48.0f / hz, 0, 0};
}

} // namespace

KT1_RATE_CASE("UFXW-MOVE-FRIGATE-FAMILY", "only tier one frigate art with the light ship wake takes the trial") {
	for (const char* name : {"t1_nav_frig_a", "t1_nav_frig_x", "t1_nav_frig_y", "t1_nav_frig_z"})
		KT1_CHECK((Ship(name).flags & Fx::UnitDefFlag::FrigateCrest) != 0);
	for (const char* name : {"", "t1_nav_frig_a_variant", "t1_nav_aa_y", "t2_nav_frig_a", "t2_nav_dest_a", "t3_nav_batt_a"})
		KT1_CHECK((Ship(name).flags & Fx::UnitDefFlag::FrigateCrest) == 0);
	KT1_CHECK((Ship("t1_nav_frig_a", "a_class=ship;a_loco=wake").flags & Fx::UnitDefFlag::FrigateCrest) == 0);
	KT1_CHECK((Ship("t1_nav_frig_a", "a_class=light_ship;a_loco=hover").flags & Fx::UnitDefFlag::FrigateCrest) == 0);
}

KT1_RATE_CASE("UFXW-MOVE-FRIGATE-EDGE", "project only forward speed, follow a turn and never propel a crest astern") {
	const int hz = testCase.StepsPerSecond();
	Rig rig(testCase, hz);
	Water(rig);
	const Env e = rig.Ask();
	std::vector<Seen> ships{Seen(0, 100)};
	auto& u = ships[0];
	Sail(u, hz);
	const int beat = hz / 5;
	for (int i = 0; i < 5 * beat; ++i) {
		if (i == beat) {
			u.sample.front = {0, 0, -1};
			u.sample.vel = {10.0f / hz, 1.0f / hz, -40.0f / hz};
		}
		if (i == 2 * beat) u.sample.vel = {0, 0, 24.0f / hz};
		if (i == 3 * beat) u.sample.vel = {24.0f / hz, 0, 0};
		if (i == 4 * beat) u.sample.vel = {};
		EmitMovement(rig.s, rig.At(i), e, Views(ships), i);
		u.view.pos.x += u.sample.vel.x;
		u.view.pos.z += u.sample.vel.z;
	}
	KT1_CHECK_EQ(rig.counters.moveBow, 2u);
	KT1_CHECK_EQ(rig.counters.moveFoam, 8u);
	const auto& bows = rig.P(Pool::MoveBow);
	const auto& p = bows.slots[0];
	KT1_CHECK(Near(p.posBirth[0], 115) && Near(p.posBirth[2], 20));
	KT1_CHECK(Near(p.velLife[0], 48) && Near(p.velLife[3], 0.4f) && Near(p.shape[3], 1.5f));
	KT1_CHECK(Near(p.color[3], 0.16f));
	const float half = p.shape[0] + (p.shape[1] - p.shape[0]) * std::sqrt(0.2f / p.velLife[3]);
	KT1_CHECK(Near(half, (4 + 18 * std::sqrt(0.2f / 5.0f)) * 15 / 24));
	const auto& turn = bows.slots[1];
	KT1_CHECK(Near(turn.posBirth[2], 5) && Near(turn.posBirth[3], 0.2f));
	KT1_CHECK(Near(turn.velLife[0], 0) && Near(turn.velLife[1], 0) && Near(turn.velLife[2], -40));
	KT1_CHECK(Near(bows.lastEnd, 0.6f));
	KT1_CHECK(Near(rig.P(Pool::MoveFoam).slots[0].posBirth[0], 85));
}

KT1_RATE_CASE("UFXW-MOVE-FRIGATE-GAP", "fractional first draw and missed steps keep the path, not a stack of births") {
	const int hz = testCase.StepsPerSecond();
	Rig rig(testCase, hz);
	Water(rig);
	const Env e = rig.Ask();
	std::vector<Seen> ships{Seen(0, 100)};
	Sail(ships[0], hz);
	auto v = Views(ships);
	EmitMovement(rig.s, rig.At(0), e, v, 0, 0.5f);
	const int end = 2 * (hz / 5);
	v[0].pos.x += 19.2f;
	for (int step = 1; step <= end; ++step) EmitMovement(rig.s, rig.At(step), e, v, end, 0.5f);
	KT1_CHECK_EQ(rig.counters.moveBow, 3u);
	KT1_CHECK_EQ(rig.counters.moveFoam, 5u);
	const auto& slots = rig.P(Pool::MoveBow).slots;
	for (int i = 0; i < 3; ++i) {
		const auto& p = slots[i];
		const float k = p.shape[3];
		const float dx = p.velLife[0] * (1.0f - std::exp(-k * 0.5f / hz)) / k;
		KT1_CHECK(Near(p.posBirth[0] + dx, 115 + i * 9.6f));
		KT1_CHECK(Near(p.posBirth[3], i * 0.2f));
	}
	v[0].visible = false;
	EmitMovement(rig.s, rig.At(end + 1), e, v, end + 1);
	v[0].visible = true;
	for (int i = end + 2; i <= 2 * end; ++i) EmitMovement(rig.s, rig.At(i), e, v, 2 * end);
	KT1_CHECK_EQ(rig.counters.moveBow, 4u);
}

KT1_RATE_CASE("UFXW-MOVE-FRIGATE-CAP", "the fast AA hull keeps the old crest and a full pool never costs stern foam") {
	const int hz = testCase.StepsPerSecond();
	Rig rig(testCase, hz);
	Water(rig, 1);
	const Env e = rig.Ask();
	std::vector<Seen> ships{Seen(0, 100), Seen(hz / 5, 100)};
	for (auto& u : ships) Sail(u, hz);
	ships[0].def = Ship("t1_nav_aa_y");
	ships[0].sample.vel = {64.0f / hz, 0, 0};
	EmitMovement(rig.s, rig.At(0), e, Views(ships), 0, 0.5f);
	KT1_CHECK_EQ(rig.counters.moveBow, 1u);
	KT1_CHECK_EQ(rig.counters.moveFoam, 2u);
	const auto& p = rig.P(Pool::MoveBow).slots[0];
	KT1_CHECK(Near(p.posBirth[0], 115) && Near(p.velLife[0], 0.01f));
	KT1_CHECK(Near(p.velLife[3], 5) && Near(p.shape[3], 0));
}

KT1_RATE_CASE("UFXW-MOVE-FRIGATE-STOP", "retire both forward arcs on the first visible stop or reverse") {
	const int hz = testCase.StepsPerSecond(), beat = hz / 5;
	for (const int direction : {0, -1}) {
		Rig rig(testCase, hz);
		Water(rig);
		const Env e = rig.Ask();
		std::vector<Seen> ships{Seen(0, 100)};
		auto& u = ships[0];
		Sail(u, hz);
		auto& pool = PoolIn(rig.s, Pool::MoveBow);
		for (int i = 0; i <= beat; ++i) {
			EmitMovement(rig.s, rig.At(i), e, Views(ships), i);
			u.view.pos.x += u.sample.vel.x;
		}
		KT1_CHECK_EQ(pool.added, 2u);
		const auto ends = pool.ends;
		pool.dirtyLo = pool.dirtyHi = 0;
		u.sample.vel.x *= static_cast<float>(direction);
		const int stop = beat + 1;
		EmitMovement(rig.s, rig.At(stop), e, Views(ships), stop, 0.5f);
		KT1_CHECK_EQ(pool.added, 2u);
		KT1_CHECK(pool.slots[0].color[3] == 0.0f && pool.slots[1].color[3] == 0.0f);
		KT1_CHECK(pool.dirtyLo == 0 && pool.dirtyHi == 2 && pool.ends == ends);
		pool.dirtyLo = pool.dirtyHi = 0;
		EmitMovement(rig.s, rig.At(stop + 1), e, Views(ships), stop + 1);
		KT1_CHECK_EQ(pool.dirtyHi, 0);
	}
}

KT1_RATE_CASE("UFXW-MOVE-FRIGATE-OWNER", "do not retire another bow in a reused slot") {
	const int hz = testCase.StepsPerSecond();
	Rig rig(testCase, hz);
	Water(rig, 1);
	const Env e = rig.Ask();
	std::vector<Seen> ships{Seen(0, 100)};
	auto& u = ships[0];
	Sail(u, hz);
	auto& pool = PoolIn(rig.s, Pool::MoveBow);
	EmitMovement(rig.s, rig.At(0), e, Views(ships), 0);
	const int next = 2 * (hz / 5);
	for (int i = 1; i < next; ++i) EmitMovement(rig.s, rig.At(i), e, Views(ships), i);
	KT1::FxDraw::ParticleAdd other;
	other.birth = pool.ends[0];
	other.life = 1.0f;
	other.color = {1, 1, 1, 0.4f};
	const auto replacement = KT1::FxDraw::AddParticle(pool, other);
	KT1_CHECK_EQ(replacement, 0);
	pool.dirtyLo = pool.dirtyHi = 0;
	u.sample.vel = {};
	EmitMovement(rig.s, rig.At(next), e, Views(ships), next);
	KT1_CHECK(Near(pool.slots[0].color[3], 0.4f) && pool.dirtyHi == 0);
	KT1_CHECK_EQ(pool.added, 2u);
}

KT1_RATE_CASE("UFXW-MOVE-FRIGATE-SIGHT", "only an observed stop on a continuous path cancels a crest") {
	const int hz = testCase.StepsPerSecond();
	for (const bool hidden : {false, true}) {
		Rig rig(testCase, hz);
		Water(rig);
		const Env e = rig.Ask();
		std::vector<Seen> ships{Seen(0, 100)};
		auto& u = ships[0];
		Sail(u, hz);
		auto& pool = PoolIn(rig.s, Pool::MoveBow);
		EmitMovement(rig.s, rig.At(0), e, Views(ships), 0);
		pool.dirtyLo = pool.dirtyHi = 0;
		u.view.visible = !hidden;
		u.sample.vel = {};
		EmitMovement(rig.s, rig.At(1), e, Views(ships), 2);
		KT1_CHECK(Near(pool.slots[0].color[3], 0.16f) && pool.dirtyHi == 0);
		u.view.visible = true;
		EmitMovement(rig.s, rig.At(2), e, Views(ships), 2);
		KT1_CHECK(Near(pool.slots[0].color[3], hidden ? 0.16f : 0.0f));
	}
}
