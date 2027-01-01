/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// M001 draw trial. Rate checks use the live movement recipe and a 48 elmo/s heading.

#include <algorithm>
#include <string_view>

#include "Game/KT1/Core/FxEvents/FxDefsPlan.h"
#include "Game/KT1/Test/TestIdent.h"
#include "Game/KT1/Test/UnitFx/UnitFxTestRig.h"

using namespace UnitFxTest;
using KT1::Test::Is;
using KT1::Test::Race;

namespace {

const KT1::Core::Ident::Unit FRIGATE = Is("T1-NAV-FRIG"), DESTROYER = Is("T2-NAV-DEST"), ESCORT = Is("T1-NAV-ESCORT", Race::Grey), NO_SHIP;

Fx::UnitDefFx Ship(const KT1::Core::Ident::Unit& is, const char* desc = "a_class=light_ship;a_loco=wake", const char* model = "ship") {
	Fx::FxEventsConfig config;
	Fx::FxFacts facts;
	Fx::FxDefsPlan plan(config, facts, {}, {});
	Fx::FxUnitFacts ship;
	ship.ident = is;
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
	ship.def = Ship(FRIGATE);
	ship.view.radius = 15;
	ship.view.groundY = -30;
	ship.view.pos = {100, 0, 20};
	ship.sample.front = {1, 0, 0};
	ship.sample.vel = {48.0f / hz, 0, 0};
}

} // namespace

KT1_RATE_CASE("UFXW-MOVE-FRIGATE-FAMILY", "only tier one frigate art with the light ship wake takes the trial") {
	for (const Race race : {Race::Human, Race::Arachnid, Race::Grey, Race::Hadean})
		KT1_CHECK((Ship(Is("T1-NAV-FRIG", race)).flags & Fx::UnitDefFlag::FrigateCrest) != 0);
	for (const auto& is : {NO_SHIP, ESCORT, Is("T2-NAV-CRUISER"), DESTROYER, Is("T3-NAV-BATT")})
		KT1_CHECK((Ship(is).flags & Fx::UnitDefFlag::FrigateCrest) == 0);
	KT1_CHECK((Ship(FRIGATE, "a_class=light_ship;a_loco=wake", "").flags & Fx::UnitDefFlag::FrigateCrest) == 0);   // no model of its own yet
	KT1_CHECK((Ship(FRIGATE, "a_class=ship;a_loco=wake").flags & Fx::UnitDefFlag::FrigateCrest) == 0);
	KT1_CHECK((Ship(FRIGATE, "a_class=light_ship;a_loco=hover").flags & Fx::UnitDefFlag::FrigateCrest) == 0);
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
	ships[0].def = Ship(ESCORT);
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

KT1_RATE_CASE("UFXW-MOVE-DESTROYER-BOW", "Human T2 destroyer follows turns and keeps stern foam astern") {
	const int hz = testCase.StepsPerSecond(), beat = hz / 5;
	constexpr auto flag = Fx::UnitDefFlag::DestroyerCrest;
	for (const auto& is : {NO_SHIP, FRIGATE, Is("T2-NAV-DEST", Race::Arachnid), Is("T2-NAV-DEST", Race::Grey), Is("T2-NAV-DEST", Race::Hadean)})
		KT1_CHECK((Ship(is).flags & flag) == 0);
	KT1_CHECK((Ship(DESTROYER, "a_class=ship;a_loco=wake").flags & flag) == 0);
	KT1_CHECK((Ship(DESTROYER, "a_class=light_ship;a_loco=hover").flags & flag) == 0);

	Rig rig(testCase, hz);
	Water(rig);
	rig.config.move.min_speed = 0.3f;
	const Env e = rig.Ask();
	std::vector<Seen> ships{Seen(0, 100)};
	auto& u = ships[0];
	Sail(u, hz);
	u.def = Ship(DESTROYER);
	KT1_CHECK((u.def.flags & flag) != 0);
	u.view.radius = 22.195423f;
	const auto& bows = rig.P(Pool::MoveBow);
	for (int i = 0; i <= 3 * beat; ++i) {
		// Row 09, f1070 and f1076 forward headings, then immediate reversal and restart.
		u.sample.front = i < beat ? Fx::Vec3{0.924f, 0, 0.381f} : Fx::Vec3{0.835f, 0, 0.550f};
		const bool reverse = i > beat && i < 3 * beat;
		const float speed = (reverse ? -18.331f : 44.0f) / hz;
		u.sample.vel = {u.sample.front.x * speed, 0, u.sample.front.z * speed};
		EmitMovement(rig.s, rig.At(i), e, Views(ships), i);
		if (i == beat) {
			KT1_CHECK_EQ(rig.counters.moveBow, 2u);
			KT1_CHECK(Near(bows.slots[1].velLife[2], 44 * 0.550f));
			KT1_CHECK(Near(bows.slots[1].velLife[3], 0.4f));
		}
		if (reverse) {
			KT1_CHECK_EQ(rig.counters.moveBow, 2u);
			KT1_CHECK(bows.slots[0].color[3] == 0 && bows.slots[1].color[3] == 0);
		}
		if (i == 2 * beat) {
			const auto& foam = rig.P(Pool::MoveFoam).slots[4];
			const float norm = std::hypot(u.sample.front.x, u.sample.front.z);
			KT1_CHECK(Near(foam.posBirth[0], u.view.pos.x - u.view.radius * u.sample.front.x / norm));
			KT1_CHECK(Near(foam.posBirth[2], u.view.pos.z - u.view.radius * u.sample.front.z / norm));
		}
		u.view.pos.x += u.sample.vel.x;
		u.view.pos.z += u.sample.vel.z;
	}
	KT1_CHECK_EQ(rig.counters.moveBow, 3u);
	KT1_CHECK_EQ(rig.counters.moveFoam, 7u);
}

KT1_RATE_CASE("UFXW-MOVE-SHIP-REST", "two idle pulses between travel and restart on both legal drafts") {
	const int hz = testCase.StepsPerSecond();
	struct Row { KT1::Core::Ident::Unit is; float groundY; };
	for (const Row& row : {Row{ESCORT, -2.0f}, Row{Is("T2-NAV-CRUISER"), -4.0f}, Row{DESTROYER, -30.0f}, Row{Is("T1-NAV-FRIG", Race::Arachnid), -30.0f}}) {
		Rig rig(testCase, hz);
		Water(rig);
		KT1::FxDraw::ParticlePoolConfig cfg;
		cfg.max = 8;
		KT1::FxDraw::InitPool(PoolIn(rig.s, Pool::MoveRipple), cfg);
		rig.config.move.ripple.every_s = 2.0f;
		rig.config.move.ripple.life = 6.0f;
		rig.config.move.min_speed = 0.3f;
		std::vector<Seen> ships{Seen(0, 100)};
		auto& u = ships[0];
		Sail(u, hz);
		u.def = Ship(row.is);
		KT1_CHECK((u.def.flags & Fx::UnitDefFlag::SurfaceHull) != 0);
		u.view.groundY = row.groundY;
		const Env e = rig.Ask();
		EmitMovement(rig.s, rig.At(0), e, Views(ships), 0);
		u.sample.vel = {};
		for (int i = 1; i < 6 * hz; ++i) EmitMovement(rig.s, rig.At(i), e, Views(ships), i);
		KT1_CHECK_EQ(rig.counters.moveBow, 1u);
		KT1_CHECK_EQ(rig.counters.moveFoam, 1u);
		KT1_CHECK_EQ(rig.counters.moveRipple, 2u);
		const auto& r = rig.P(Pool::MoveRipple).slots;
		KT1_CHECK(Near(r[0].posBirth[3], 2.0f) && Near(r[1].posBirth[3], 4.0f));
		KT1_CHECK(Near(r[1].posBirth[0], 100.0f) && Near(r[1].posBirth[1], 0.8f));
		u.sample.vel = {48.0f / hz, 0, 0};
		EmitMovement(rig.s, rig.At(6 * hz), e, Views(ships), 6 * hz);
		KT1_CHECK_EQ(rig.counters.moveBow, 2u);
		KT1_CHECK_EQ(rig.counters.moveFoam, 2u);
		KT1_CHECK_EQ(rig.counters.moveRipple, 2u);
	}
}

KT1_RATE_CASE("UFXW-MOVE-SHIP-DEAD", "a killed ship makes no more wake or idle rings while its hull goes down") {
	const int hz = testCase.StepsPerSecond();
	Rig rig(testCase, hz);
	Water(rig);
	KT1::FxDraw::ParticlePoolConfig cfg;
	cfg.max = 8;
	KT1::FxDraw::InitPool(PoolIn(rig.s, Pool::MoveRipple), cfg);
	rig.config.move.ripple.every_s = 2.0f;
	rig.config.move.ripple.life = 6.0f;
	rig.config.move.min_speed = 0.3f;
	std::vector<Seen> ships{Seen(0, 100)};
	auto& u = ships[0];
	Sail(u, hz);
	const Env e = rig.Ask();
	for (int i = 0; i <= 2 * hz; ++i) {
		if (i > 0) u.sample.vel = {};
		EmitMovement(rig.s, rig.At(i), e, Views(ships), i);
	}
	KT1_CHECK_EQ(rig.counters.moveFoam, 1u);
	KT1_CHECK_EQ(rig.counters.moveRipple, 1u);
	u.sample.flags |= Fx::UnitFlag::Dead;
	for (int i = 2 * hz + 1; i < 8 * hz; ++i) {
		u.sample.vel = i < 4 * hz ? Vec3{48.0f / hz, 0, 0} : Vec3{};   // killed under way, it drifts on and stops
		EmitMovement(rig.s, rig.At(i), e, Views(ships), i);
	}
	KT1_CHECK_EQ(rig.counters.moveFoam, 1u);
	KT1_CHECK_EQ(rig.counters.moveBow, 1u);
	KT1_CHECK_EQ(rig.counters.moveRipple, 1u);
}

KT1_RATE_CASE("UFXW-MOVE-SHIP-SHALLOW", "no new idle source for land, dry hover, submarine or excluded ships") {
	const int hz = testCase.StepsPerSecond();
	Rig rig(testCase, hz);
	KT1::FxDraw::ParticlePoolConfig cfg;
	cfg.max = 16;
	KT1::FxDraw::InitPool(PoolIn(rig.s, Pool::MoveRipple), cfg);
	rig.config.move.ripple.every_s = 0.01f;
	rig.config.move.ripple.life = 6.0f;
	std::vector<Seen> ships;
	for (int i = 0; i < 10; ++i) {
		auto& u = ships.emplace_back(i, 100);
		u.def = Ship(ESCORT);
		u.view.groundY = -2.0f;
		u.view.pos.y = 0.0f;
	}
	ships[0].def = Ship(NO_SHIP, "a_loco=treads");
	ships[1].def = Ship(NO_SHIP, "a_loco=hover");
	ships[1].view.groundY = 0.0f;  // M013 admits idle hover over shallow water.
	ships[2].def = Ship(NO_SHIP, "a_loco=submarine");
	ships[3].view.groundY = -1.99f;
	ships[4].view.groundY = 0.0f;
	ships[5].view.visible = false;
	ships[6].view.icon = true;
	ships[7].sample.flags |= Fx::UnitFlag::Carried;
	ships[8].sample.build = 0.9f;
	ships[9].view.dist = rig.config.move.near_dist + 1.0f;
	EmitMovement(rig.s, rig.At(0), rig.Ask(), Views(ships), 0);
	KT1_CHECK(rig.s.movers.empty());
	KT1_CHECK_EQ(rig.counters.moveRipple, 0u);
}

KT1_RATE_CASE("UFXW-MOVE-SHIP-LIMITS", "only a surface hull in navigable water can wake") {
	const int hz = testCase.StepsPerSecond();
	Rig rig(testCase, hz);
	Water(rig);
	KT1::FxDraw::ParticlePoolConfig cfg;
	cfg.max = 16;
	for (Pool p : {Pool::MoveBubble, Pool::MoveRipple, Pool::MoveSpray})
		KT1::FxDraw::InitPool(PoolIn(rig.s, p), cfg);
	std::vector<Seen> ships;
	for (int i = 0; i < 6; ++i) {
		auto& u = ships.emplace_back(i, 100);
		Sail(u, hz);
		u.def = Ship(ESCORT);
		u.view.groundY = -2.0f;
	}
	ships[0].view.groundY = 1.0f;
	ships[1].view.groundY = 0.0f;
	ships[2].view.groundY = -1.99f;
	ships[3].view.pos.y = -9.0f;
	ships[4].view.pos.y = 4.0f;
	ships[5].def = Ship(NO_SHIP, "a_loco=submarine");
	ships[5].def.flags |= Fx::UnitDefFlag::Submarine;
	ships[5].view.pos.y = -12.0f;
	ships[5].view.groundY = -30.0f;
	const Env e = rig.Ask();
	for (int i = 0; i < hz; ++i)
		EmitMovement(rig.s, rig.At(i), e, Views(ships), i);
	KT1_CHECK_EQ(rig.counters.moveBow, 0u);
	KT1_CHECK_EQ(rig.counters.moveFoam, 0u);
	KT1_CHECK_EQ(rig.counters.moveRipple, 0u);
	KT1_CHECK_EQ(rig.counters.moveSpray, 0u);
	KT1_CHECK(rig.counters.moveBubble > 0u);
	const auto& bubbles = rig.P(Pool::MoveBubble);
	for (int i = 0; i < bubbles.used; ++i) KT1_CHECK(Near(bubbles.slots[i].posBirth[1], -12.0f));
}

KT1_RATE_CASE("UFXW-MOVE-RING-FADE", "a unit that sets off takes its idle rings with it; one at rest keeps its own") {
	const int hz = testCase.StepsPerSecond();
	Rig rig(testCase, hz);
	KT1::FxDraw::ParticlePoolConfig cfg;
	cfg.max = 16;
	KT1::FxDraw::InitPool(PoolIn(rig.s, Pool::MoveRipple), cfg);
	rig.config.move.ripple.every_s = 2.0f;
	rig.config.move.ripple.life = 6.0f;
	rig.config.move.min_speed = 0.3f;
	std::vector<Seen> units{Seen(0, 100), Seen(1, 100)};
	units[0].view.pos.x = 100;
	units[1].view.pos.x = 200;
	for (auto& u : units) {
		u.def.loco = Fx::Locomotion::Hover;
		u.view.radius = 12;
		u.view.groundY = -30;
		u.view.pos.y = 6;
	}
	const Env e = rig.Ask();
	const auto run = [&](int from, int to) {
		for (int i = from; i < to; ++i) EmitMovement(rig.s, rig.At(i), e, Views(units), i);
	};
	const auto& rings = rig.P(Pool::MoveRipple);
	const auto alpha = [&](float x) {      // the strongest ring at a unit's place
		float most = 0.0f;
		for (int32_t i = 0; i < rings.used; ++i)
			if (Near(rings.slots[i].posBirth[0], x)) most = std::max(most, rings.slots[i].color[3]);
		return most;
	};
	const float full = rig.config.move.ripple.alpha;
	run(0, 3 * hz);
	const auto born = rig.counters.moveRipple;
	KT1_CHECK(born >= 3u && Near(alpha(100), full) && Near(alpha(200), full));
	units[0].sample.vel = {24.0f / hz, 0, 0};
	run(3 * hz, 3 * hz + hz / 10);
	KT1_CHECK(alpha(100) > 0.0f && alpha(100) < full);     // it fades, it doesn't blink out
	run(3 * hz + hz / 10, 4 * hz - 1);
	KT1_CHECK(alpha(100) == 0.0f && Near(alpha(200), full));
	units[0].sample.vel = {};
	run(4 * hz - 1, 6 * hz);
	KT1_CHECK(rig.counters.moveRipple > born && Near(alpha(100), full));     // at rest again: a new ring
}
