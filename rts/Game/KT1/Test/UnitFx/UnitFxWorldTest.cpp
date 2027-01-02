/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitFx Core tests: footfalls, trails, craters, burning plants, heavy hits, wreck scorches and the header's own
// functions (LUA-FREE D03).

#include <algorithm>

#include "Game/KT1/Test/UnitFx/UnitFxTestRig.h"

using namespace UnitFxTest;
using KT1::FxDecals::MarkKind;

namespace {

BlastIn At(Fx::BlastClass cls, float x, float groundY, float above = 0.0f) {
	BlastIn in;
	in.cls = cls;
	in.pos = {x, groundY + above, 0};
	in.groundY = groundY;
	return in;
}

} // namespace

KT1_CASE("UFXW-MOVE-GAP", "a half-second draw stall spaces the local dust along the path, never across a cut") {
	Rig rig(testCase, 30);
	KT1::FxDraw::ParticlePoolConfig cfg;
	cfg.max = 64;
	KT1::FxDraw::InitPool(PoolIn(rig.s, Pool::MoveDust), cfg);
	auto& dust = rig.config.move.dust_types.emplace_back();
	dust.biome = "tundra";
	dust.look.every_s = 0.1f;
	dust.look.rgb[0] = 0.75f;
	Env e = rig.Ask();
	e.world.biomeAt = [](void*, const Vec3&) -> std::string_view { return "tundra"; };
	std::vector<Seen> units{Seen(0, 100)};
	units[0].def.loco = Fx::Locomotion::Treads;
	units[0].sample.vel = {1, 0, 0};
	units[0].sample.front = {1, 0, 0};
	auto views = Views(units);
	views[0].radius = 8;
	EmitMovement(rig.s, rig.At(0), e, views, 0);
	views[0].pos.x = 15;
	for (int step = 1; step <= 15; ++step) EmitMovement(rig.s, rig.At(step), e, views, 15);
	KT1_CHECK_EQ(rig.counters.moveCatchup, 14u);
	KT1_CHECK_EQ(rig.counters.moveDust, 6u);
	for (int i = 0; i < 6; ++i) {
		const auto& p = rig.P(Pool::MoveDust).slots[i];
		KT1_CHECK(Near(p.posBirth[0], 3.0f * i - 8.0f) && Coloured(p, 0.75f, 1, 1));
	}
	views[0].pos.x = 500;
	for (int step = 16; step <= 21; ++step) EmitMovement(rig.s, rig.At(step), e, views, 21);
	views[0].visible = false;
	EmitMovement(rig.s, rig.At(22), e, views, 22);
	views[0].visible = true;
	for (int step = 23; step <= 27; ++step) EmitMovement(rig.s, rig.At(step), e, views, 27);
	KT1_CHECK_EQ(rig.counters.moveCatchup, 14u);
	KT1_CHECK_EQ(rig.counters.moveDust, 8u);
}

KT1_RATE_CASE("UFXW-MOVE-CRAWLER", "one dry wheel per existing heavy dust beat, including a turn and backing") {
	const int hz = testCase.StepsPerSecond();
	Rig rig(testCase, hz);
	const int period = KT1::Core::Rate::Every(0.1f);
	KT1::FxDraw::ParticlePoolConfig cfg;
	cfg.max = 16;
	KT1::FxDraw::InitPool(PoolIn(rig.s, Pool::MoveDust), cfg);
	auto& dust = rig.config.move.dust;
	dust.every_s = 0.1f;
	dust.life = 3.0f;
	auto& local = rig.config.move.dust_types.emplace_back();
	local.biome = "meadow";
	local.look = dust;
	local.look.rgb[0] = 0.7f;
	local.look.life = 6.0f;
	Env e = rig.Ask();
	e.world.biomeAt = [](void*, const Vec3& p) -> std::string_view { return p.z > 100 ? "meadow" : "other"; };
	e.world.ground = [](void*, float x, float z) { return 0.1f * x + 0.2f * z; };
	Seen u(0, 100);
	constexpr char NAME[] = "t4_land_mega_a";
	std::copy_n(NAME, sizeof(NAME), u.def.name);
	u.def.loco = Fx::Locomotion::Treads;
	u.view.pos = {100, 30, 100};
	u.view.groundY = 30;
	u.view.radius = 30.417675f * 1.262f;
	const float speed = 14.0f / hz;
	u.sample.front = {0, 0, 1};
	u.sample.vel = {0, 0, speed};
	auto emit = [&](int step) { EmitMovement(rig.s, rig.At(step), e, {&u.Get(), 1}, step); };
	for (int i = 0; i < period * 4; ++i) emit(i);
	KT1_CHECK_EQ(rig.counters.moveDust, 4u);
	const auto& slots = rig.P(Pool::MoveDust).slots;
	const float xs[] = {96.3402f, 107.4458f, 103.6598f, 92.5542f};
	for (int i = 0; i < 4; ++i) {
		const float z = i % 2 == 0 ? 124.7352f : 81.3224f;
		const auto& p = slots[i];
		KT1_CHECK(Near(p.posBirth[0], xs[i]) && Near(p.posBirth[2], z));
		KT1_CHECK(Near(p.posBirth[1], 0.1f * xs[i] + 0.2f * z + 1.5f));
		KT1_CHECK(Near(p.velLife[2], -3) && Near(p.velLife[3], 3));
	}
	KT1_CHECK(Coloured(slots[0], 0.7f, 1, 1));
	u.sample.front = {1, 0, 0};
	u.sample.vel = {-speed, 0, 0};
	emit(period * 4);
	KT1_CHECK_EQ(rig.counters.moveDust, 5u);
	KT1_CHECK(Near(slots[4].posBirth[0], 81.3224f) && Near(slots[4].posBirth[2], 92.5542f));
	KT1_CHECK(Near(slots[4].velLife[0], 3));
	e.world.ground = [](void*, float x, float) { return x > 80 ? -1.0f : 2.0f; };
	emit(period * 5);  // dry stern, wet wheel
	e.world.ground = [](void*, float, float) { return 0.0f; };
	local.look.every_s = 0.0f;
	emit(period * 6);  // disabled wheel biome
	local.look.every_s = 0.1f;
	e.world.ground = [](void*, float x, float) { return x < 80 ? -1.0f : 2.0f; };
	emit(period * 7);  // wet stern, dry wheel
	e.world.ground = [](void*, float, float) { return 0.0f; };
	dust.every_s = 0.0f;
	emit(period * 8);  // disabled stern
	dust.every_s = 0.1f;
	u.sample.vel = {};
	emit(period * 9);
	u.sample.vel = {speed, 0, 0};
	u.view.visible = false;
	emit(period * 10);
	u.view.visible = true;
	u.sample.flags |= Fx::UnitFlag::Carried;
	emit(period * 11);
	u.sample.flags = Fx::UnitFlag::Active;
	KT1_CHECK_EQ(rig.counters.moveDust, 5u);
	u.def.name[0] = 'x';
	emit(period * 12);
	KT1_CHECK_EQ(rig.counters.moveDust, 6u);
	KT1_CHECK(Near(slots[5].posBirth[0], 100 - u.view.radius) && Near(slots[5].posBirth[2], 100));
	u.def.name[0] = 't';
	cfg.max = 0;
	KT1::FxDraw::InitPool(PoolIn(rig.s, Pool::MoveDust), cfg);
	emit(period * 13);
	KT1_CHECK_EQ(rig.counters.moveDust, 6u);
}

KT1_CASE("UFXW-MOVE-WATER", "ship, shallow hover, idle hull and submarine get distinct movement layers") {
	Rig rig(testCase, 30);
	KT1::FxDraw::ParticlePoolConfig cfg;
	cfg.max = 8;
	for (Pool p : {Pool::MoveFoam, Pool::MoveBow, Pool::MoveBubble, Pool::MoveRipple, Pool::MoveSpray, Pool::MoveDust})
		KT1::FxDraw::InitPool(PoolIn(rig.s, p), cfg);
	auto& m = rig.config.move;
	m.foam.every_s = m.bow.every_s = m.bubble.every_s = m.ripple.every_s = m.spray.every_s = 0.01f;
	Env e = rig.Ask();
	std::vector<Seen> units;
	for (int i = 0; i < 5; ++i) {
		auto& u = units.emplace_back(i, 100);
		u.view.groundY = i == 1 ? -2.0f : -30.0f;
		u.view.pos.y = i == 3 ? -12.0f : (i == 1 ? 6.0f : 0.0f);
		u.view.radius = 16;
		u.sample.vel = {i == 2 ? 0.0f : 1.0f, 0, 0};
		u.sample.front = {1, 0, 0};
	}
	units[1].def.loco = Fx::Locomotion::Hover;
	units[4].sample.flags |= Fx::UnitFlag::Carried;
	auto views = Views(units);
	EmitMovement(rig.s, rig.At(0), e, views, 0);
	KT1_CHECK_EQ(rig.counters.moveFoam, 2u);
	KT1_CHECK_EQ(rig.counters.moveBow, 1u);
	KT1_CHECK_EQ(rig.counters.moveSpray, 1u);
	KT1_CHECK_EQ(rig.counters.moveBubble, 1u);
	KT1_CHECK_EQ(rig.counters.moveRipple, 1u);
	KT1_CHECK_EQ(rig.counters.moveDust, 0u);
	KT1_CHECK(Near(rig.P(Pool::MoveBow).slots[0].posBirth[0], 16));
	KT1_CHECK(Near(rig.P(Pool::MoveFoam).slots[0].posBirth[0], -16));
}

KT1_RATE_CASE("UFXW-MOVE-HOVER", "a short hover crest moves with the leading edge even during a sideslip") {
	const int hz = testCase.StepsPerSecond();
	Rig rig(testCase, hz);
	KT1::FxDraw::ParticlePoolConfig cfg;
	cfg.max = 16;
	for (Pool p : {Pool::MoveBow, Pool::MoveFoam, Pool::MoveSpray})
		KT1::FxDraw::InitPool(PoolIn(rig.s, p), cfg);
	auto& m = rig.config.move;
	m.foam.every_s = 0.1f;
	m.bow.every_s = m.spray.every_s = 0.2f;
	m.bow.life = 5.0f;
	m.foam.life = 3.5f;
	m.foam.size0 = 7.5f;
	m.foam.size1 = 10.5f;
	m.foam.alpha = 0.44f;
	m.bow.alpha = 0.16f;
	Env e = rig.Ask();
	std::vector<Seen> units{Seen(0, 100)};
	auto& u = units[0];
	u.def.loco = Fx::Locomotion::Hover;
	u.view.groundY = -2;
	u.view.radius = m.ref_radius;
	const float speed = 30.0f / hz;
	u.sample.vel = {speed, 1, 0};
	u.sample.front = {1, 0, 0};
	auto views = Views(units);
	for (int step = 0; step < hz; ++step) {
		if (step == hz / 5) u.sample.vel = {0, -1, -speed};
		EmitMovement(rig.s, rig.At(step), e, views, step);
		views[0].pos.x += u.sample.vel.x;
		views[0].pos.z += u.sample.vel.z;
	}
	// Every 0.1 s of foam survives the turn. Each 0.2 s spray opportunity funds exactly one spray or crest.
	KT1_CHECK_EQ(rig.counters.moveSpray, 2u);
	KT1_CHECK_EQ(rig.counters.moveBow, 3u);
	KT1_CHECK_EQ(rig.counters.moveFoam, 10u);
	const auto& foam = rig.P(Pool::MoveFoam).slots;
	for (int i = 0; i < 10; ++i) {
		KT1_CHECK(Near(foam[i].posBirth[3], 0.1f * i));
		KT1_CHECK(Near(foam[i].posBirth[0], u.view.pos.x - u.view.radius + 3 * (i < 2 ? i : 2)));
		KT1_CHECK(Near(foam[i].posBirth[2], u.view.pos.z - 3 * (i < 2 ? 0 : i - 2)));
	}
	const auto& spray = rig.P(Pool::MoveSpray).slots;
	const auto& crests = rig.P(Pool::MoveBow).slots;
	for (int i = 0; i < 5; ++i)
		KT1_CHECK(Near((i % 2 == 0 ? crests : spray)[i / 2].posBirth[3], 0.2f * i));
	KT1_CHECK(Near(crests[0].posBirth[0], u.view.pos.x + u.view.radius));
	KT1_CHECK(Near(crests[1].posBirth[2], u.view.pos.z - 6 - u.view.radius));
	KT1_CHECK(Near(crests[0].velLife[0], 30) && Near(crests[1].velLife[2], -30));
	KT1_CHECK(Near(crests[0].velLife[1], 0) && Near(crests[1].velLife[1], 0));
	KT1_CHECK(Near(crests[0].velLife[3], 0.5f) && Near(crests[0].shape[3], 1.5f));
	KT1_CHECK(Near(crests[0].shape[0], m.foam.size0) && Near(crests[0].shape[1], m.foam.size0));
	KT1_CHECK(Near(crests[0].color[3], m.foam.alpha));
}

KT1_CASE("UFXW-MOVE-HOVER-POOL", "at the bow cap restore spray, keep every stern sample and leave room for the ship") {
	Rig rig(testCase, 30);
	KT1::FxDraw::ParticlePoolConfig cfg;
	cfg.max = 2;
	for (Pool p : {Pool::MoveBow, Pool::MoveSpray})
		KT1::FxDraw::InitPool(PoolIn(rig.s, p), cfg);
	cfg.max = 3;
	KT1::FxDraw::InitPool(PoolIn(rig.s, Pool::MoveFoam), cfg);
	auto& m = rig.config.move;
	m.foam.every_s = m.bow.every_s = m.spray.every_s = 0.01f;
	m.foam.alpha = 0.25f;
	Env e = rig.Ask();
	std::vector<Seen> units;
	for (int id : {0, 2, 4, 6}) {
		auto& u = units.emplace_back(id, 100);
		u.view.visible = id != 0;
		u.view.groundY = -30;
		u.view.pos.y = 0;
		u.view.radius = 12;
		u.sample.vel = {1, 0, 0};
		u.sample.front = {1, 0, 0};
		if (id != 6) u.def.loco = Fx::Locomotion::Hover;
	}
	auto views = Views(units);
	EmitMovement(rig.s, rig.At(0), e, views, 0);
	KT1_CHECK_EQ(rig.counters.moveBow, 2u);
	KT1_CHECK_EQ(rig.counters.moveFoam, 3u);
	KT1_CHECK_EQ(rig.counters.moveSpray, 1u);
	const auto& fallback = rig.P(Pool::MoveSpray).slots[0];
	KT1_CHECK(Near(fallback.posBirth[0], views[2].pos.x - 12));
	KT1_CHECK(Near(fallback.color[3], m.spray.alpha) && Near(fallback.velLife[3], m.spray.life));
	KT1_CHECK(Near(rig.P(Pool::MoveBow).slots[0].posBirth[0], views[1].pos.x + 12));
	for (int i = 0; i < 3; ++i)
		KT1_CHECK(Near(rig.P(Pool::MoveFoam).slots[i].posBirth[0], views[i + 1].pos.x - 12));
	KT1_CHECK(Near(rig.P(Pool::MoveBow).slots[1].posBirth[0], views[3].pos.x + 12));
	const auto& bows = rig.P(Pool::MoveBow).slots;
	KT1_CHECK(Near(bows[0].color[3], m.foam.alpha));
	KT1_CHECK(Near(bows[1].color[3], m.bow.alpha) && Near(bows[1].velLife[3], m.bow.life));
	KT1_CHECK(Near(bows[1].shape[3], 0));
}

KT1_CASE("UFXW-FOOT", "dust in the biome's colour on the ground, a ring for large walkers, spray and silt in water") {
	Rig rig(testCase, 30);
	Env e = rig.Ask();
	e.biome = "tundra";
	Walkers w;
	Footfall(rig.s, rig.At(10), e, w, 1, {10, 5, 10}, 5, Fx::SizeBucket::M, 2, 1);
	KT1_CHECK_EQ(rig.Added(Pool::Smoke), 2u);
	const auto& dust = rig.P(Pool::Smoke).slots[0];
	KT1_CHECK(Coloured(dust, 0.86f, 0.9f, 0.95f) && Near(dust.posBirth[1], 6) && Near(dust.shape[0], 3));
	Footfall(rig.s, rig.At(10), e, w, 2, {10, 5, 10}, 5, Fx::SizeBucket::L, 2, 1);
	KT1_CHECK_EQ(rig.Added(Pool::Smoke), 2u + 6u);
	KT1_CHECK(Near(rig.P(Pool::Smoke).slots[2].shape[0], 3 * 1.7f));
	Footfall(rig.s, rig.At(10), e, w, 3, {10, -1, 10}, -20, Fx::SizeBucket::M, 2, 1);
	KT1_CHECK_EQ(rig.Added(Pool::Spark), 3u);
	KT1_CHECK(Near(rig.P(Pool::Spark).slots[0].posBirth[1], 0));
	Footfall(rig.s, rig.At(10), e, w, 4, {10, -30, 10}, -40, Fx::SizeBucket::M, 2, 1);
	KT1_CHECK_EQ(rig.Added(Pool::Smoke), 10u);
	KT1_CHECK(Coloured(rig.P(Pool::Smoke).slots[8], 0.5f, 0.46f, 0.38f));
	KT1_CHECK_EQ(rig.counters.foot, 4u);
	Footfall(rig.s, rig.At(10), e, w, 5, {10, -3, 10}, -20, Fx::SizeBucket::M, 2, 1);
	KT1_CHECK_EQ(rig.Added(Pool::Spark), 6u);
	KT1_CHECK(Near(rig.P(Pool::Spark).slots[3].posBirth[1], 0));
}

KT1_CASE("UFXW-FOOT-RULES", "six legs: every second contact; far contacts skip; the walker cap counts the last second") {
	Rig rig(testCase, 30);
	rig.config.walker_caps = {{0, 0}, {1, 1}};
	Env e = rig.Ask();
	Walkers w;
	Footfall(rig.s, rig.At(0), e, w, 1, {0, 0, 0}, 0, Fx::SizeBucket::M, 6, 1);
	KT1_CHECK_EQ(rig.counters.foot, 0u);
	Footfall(rig.s, rig.At(0), e, w, 1, {0, 0, 0}, 0, Fx::SizeBucket::M, 6, 2);
	KT1_CHECK_EQ(rig.counters.foot, 1u);
	Footfall(rig.s, rig.At(0), e, w, 1, {5000, 0, 0}, 0, Fx::SizeBucket::M, 2, 2);
	KT1_CHECK_EQ(rig.counters.skipped[size_t(Skip::Far)], 1u);
	CountWalkers(w, rig.At(15), &rig.counters);
	KT1_CHECK_EQ(w.counted, 1);
	Footfall(rig.s, rig.At(16), e, w, 2, {0, 0, 0}, 0, Fx::SizeBucket::M, 2, 2);
	KT1_CHECK_EQ(rig.counters.skipped[size_t(Skip::Cap)], 1u);
	Footfall(rig.s, rig.At(16), e, w, 1, {0, 0, 0}, 0, Fx::SizeBucket::M, 2, 2);
	KT1_CHECK_EQ(rig.counters.foot, 2u);
	CountWalkers(w, rig.At(90), &rig.counters);
	KT1_CHECK_EQ(w.counted, 0);
}

KT1_CASE("UFXW-WRECK-AFLOAT", "a wreck afloat or sinking leaves no trail; one that falls over water does") {
	Rig rig(testCase, 30);
	const Env e = rig.Ask();
	rig.scene.groundY = -40.0f;
	std::vector<Fx::FeatureFxSample> wrecks(2);
	wrecks[0].pos = {0, 0, 0};
	wrecks[1].pos = {0, -20, 0};
	EmitWreckTrails(rig.s, rig.At(3), e, wrecks);
	KT1_CHECK_EQ(rig.counters.wreckTrail, 0u);
	wrecks[1].pos = {0, 20, 0};
	EmitWreckTrails(rig.s, rig.At(6), e, wrecks);
	KT1_CHECK_EQ(rig.counters.wreckTrail, 1u);
}

KT1_CASE("UFXW-TRAILS", "pieces smoke every other step and spark on even ids; wrecks in the air and high fast aircraft trail") {
	Rig rig(testCase, 30);
	const Env e = rig.Ask();
	std::vector<Fx::ShotSample> pieces(3);
	for (auto& p : pieces) p.piece = 1, p.seen = 1, p.pos = {0, 50, 0};
	pieces[2].piece = 0;
	const std::vector<int32_t> ids{2, 3, 4};
	for (int32_t step = 0; step < 8; step++) EmitPieceTrails(rig.s, rig.At(step), e, pieces, ids);
	KT1_CHECK_EQ(rig.counters.pieceTrail, 8u);
	KT1_CHECK_EQ(rig.Added(Pool::Smoke), 8u);
	KT1_CHECK_EQ(rig.Added(Pool::Spark), 2u);     // id 2 on steps 2 and 6; id 3 never
	std::vector<Fx::FeatureFxSample> wrecks(2);
	wrecks[0].pos = {0, 20, 0};
	wrecks[1].pos = {0, 3, 0};
	EmitWreckTrails(rig.s, rig.At(3), e, wrecks);
	EmitWreckTrails(rig.s, rig.At(4), e, wrecks);
	KT1_CHECK_EQ(rig.counters.wreckTrail, 1u);
	std::vector<Seen> air{Seen(1, 100), Seen(2, 100)};
	for (Seen& u : air) u.def.flags = Fx::UnitDefFlag::CanFly | Fx::UnitDefFlag::Contrail, u.def.speed = 0, u.view.pos.y = 200;     // no top speed known: the fixed floor
	air[0].sample.vel = {3, 0, 0};
	air[1].sample.vel = {1, 0, 0};     // 30 elmos/s: too slow
	EmitContrails(rig.s, rig.At(6), e, Views(air));
	KT1_CHECK_EQ(rig.counters.contrail, 1u);
	KT1_CHECK_EQ(rig.s.tails.size(), 1u);
	KT1_CHECK(Near(rig.s.tails[0].last[0].x, 100 - 6, 0.01f));     // no piece: behind the hull
	KT1_CHECK_EQ(rig.s.contrails.used, 0);                           // a first look lays no ribbon
}

KT1_CASE("FX-CONTRAIL-RIBBON", "a contrail is a continuous ribbon from each contrail piece, 1.5 s long, fading with age") {
	Rig rig(testCase, 30);
	const Env e = rig.Ask();
	std::vector<Seen> air{Seen(1, 100)};
	air[0].def.flags = Fx::UnitDefFlag::CanFly | Fx::UnitDefFlag::Contrail;
	air[0].def.speed = 100.0f;   // 80 elmos/s gate: 3 per step clears it, 1 per step does not
	air[0].view.pos = {100, 200, 50};
	air[0].sample.pos = {100, 200, 50};
	air[0].sample.vel = {3, 0, 0};
	Fx::ContrailSample bones;
	bones.count = 2;
	bones.point[0] = {95, 200, 40};
	bones.point[1] = {95, 200, 60};
	std::vector<SeenUnit> v = Views(air);
	v[0].contrail = &bones;
	EmitContrails(rig.s, rig.At(6), e, v);
	KT1_CHECK_EQ(rig.s.contrails.used, 0);
	// the hull is drawn ahead of its step: the pieces move with it
	air[0].sample.pos = {109, 200, 50};
	bones.point[0] = {104, 200, 40};
	bones.point[1] = {104, 200, 60};
	v[0].pos.x = 110;
	EmitContrails(rig.s, rig.At(9), e, v);
	KT1_CHECK_EQ(rig.s.contrails.used, 2);                       // one segment for each piece
	const auto& seg = rig.s.contrails.slots[0];
	KT1_CHECK(Near(seg.p0t[0], 95) && Near(seg.p1t[0], 105) && Near(seg.p0t[2], 40));
	KT1_CHECK(Near(seg.shape[2], 1.5f));                         // its life: the original's 15 ticks
	KT1_CHECK(Near(seg.p1t[3] - seg.p0t[3], 0.1f, 1e-3f));
	KT1_CHECK(Near(rig.s.tails[0].u[0], 10, 0.01f));             // the texture runs on along the ribbon
	// a look the aircraft misses starts its ribbons afresh: no segment across the gap
	EmitContrails(rig.s, rig.At(12), e, {});
	EmitContrails(rig.s, rig.At(15), e, v);
	KT1_CHECK_EQ(rig.s.contrails.used, 2);
	// too slow: no tail kept
	air[0].sample.vel = {1, 0, 0};
	EmitContrails(rig.s, rig.At(18), e, v);
	KT1_CHECK_EQ(rig.s.tails.size(), 0u);
}

KT1_CASE("UFXW-CONTRAIL-FUEL", "an aircraft with an empty tank, or whose def lists no contrail, leaves none") {
	Rig rig(testCase, 30);
	const Env e = rig.Ask();
	std::vector<Seen> air{Seen(1, 100), Seen(2, 100), Seen(3, 100)};
	for (Seen& u : air) u.def.flags = Fx::UnitDefFlag::CanFly | Fx::UnitDefFlag::Contrail, u.view.pos.y = 200, u.sample.vel = {5, 0, 0};
	air[1].sample.flags |= Fx::UnitFlag::NoFuel;
	air[2].def.flags = Fx::UnitDefFlag::CanFly;
	EmitContrails(rig.s, rig.At(6), e, Views(air));
	KT1_CHECK_EQ(rig.counters.contrail, 1u);
}

KT1_CASE("UFXW-TRAIL-VIEW", "distant and enemy cloaked aircraft never reveal themselves through their trails") {
	Rig rig(testCase, 30);
	const Env e = rig.Ask();
	std::vector<Seen> air{Seen(1, 100), Seen(2, 100, 5000)};
	for (Seen& u : air) {
		u.def.flags = Fx::UnitDefFlag::CanFly | Fx::UnitDefFlag::Contrail;
		u.view.pos.y = 200;
		u.sample.vel = {5, 0, 0};
	}
	air[0].sample.flags |= Fx::UnitFlag::Cloaked;
	EmitContrails(rig.s, rig.At(6), e, Views(air));
	EmitExhaust(rig.s, rig.At(6), e, Views(air));
	KT1_CHECK_EQ(rig.Total(), 0u);
	air[0].view.allied = true;
	EmitContrails(rig.s, rig.At(12), e, Views(air));
	EmitExhaust(rig.s, rig.At(12), e, Views(air));
	KT1_CHECK_EQ(rig.counters.contrail, 1u);
	KT1_CHECK_EQ(rig.counters.exhaust, 1u);
}

KT1_CASE("UFXW-CONTRAIL-TOP", "contrails show only near the aircraft's own top speed, as in the original") {
	Rig rig(testCase, 30);
	const Env e = rig.Ask();
	std::vector<Seen> air{Seen(1, 100), Seen(2, 100), Seen(3, 100)};
	for (Seen& u : air) u.def.flags = Fx::UnitDefFlag::CanFly | Fx::UnitDefFlag::Contrail, u.view.pos.y = 200, u.view.allied = true;
	air[0].def.speed = 300, air[0].sample.vel = {5, 0, 0};     // 150 of 300 elmos/s: below 0.8, none
	air[1].def.speed = 160, air[1].sample.vel = {5, 0, 0};     // 150 of 160: near top speed
	air[2].sample.vel = {5, 0, 0};                             // no top speed known: the fixed floor (60)
	EmitContrails(rig.s, rig.At(6), e, Views(air));
	KT1_CHECK_EQ(rig.counters.contrail, 2u);
}

KT1_CASE("UFXW-CONTRAIL-GROUND-SPEED", "a contrail goes by speed over the ground at any height; a climb adds nothing") {
	Rig rig(testCase, 30);
	const Env e = rig.Ask();
	KT1_CHECK(rig.config.trails.contrail_min_height == 0.0f);
	std::vector<Seen> air{Seen(1, 100), Seen(2, 100), Seen(3, 100)};
	for (Seen& u : air) u.def.flags = Fx::UnitDefFlag::CanFly | Fx::UnitDefFlag::Contrail, u.def.speed = 160, u.view.pos.y = 20, u.view.allied = true;
	air[0].sample.vel = {5, 0, 0};           // 150 of 160 elmos/s, low
	air[1].sample.vel = {3, 4, 0};           // 150 along its path, 90 over the ground
	air[2].sample.vel = {3, 0, 4};           // 150 over the ground
	EmitContrails(rig.s, rig.At(6), e, Views(air));
	KT1_CHECK_EQ(rig.counters.contrail, 2u);
	KT1_CHECK_EQ(rig.s.tails.size(), 2u);
	KT1_CHECK_EQ(rig.s.tails[1].unit, 3);
}

KT1_CASE("UFXW-CONTRAIL-VIEW-WIDTH", "the contrail cutoff goes by the width of the view at the aircraft's depth, not by its distance") {
	Rig rig(testCase, 30);
	Env e = rig.Ask();
	const float eye[3] = {0, 200, 0}, dir[3] = {1, 0, 0};
	e.viewWidth = KT1::Core::MeshDissolve::WidthRowOf(eye, dir, 0.5f);     // as wide as deep: 160 map units at 1280 elmos
	e.viewWidthKnown = true;
	std::vector<Seen> air{Seen(1, 100, 1270), Seen(2, 100, 1290), Seen(3, 100, 1700)};
	for (Seen& u : air) u.def.flags = Fx::UnitDefFlag::CanFly | Fx::UnitDefFlag::Contrail, u.def.speed = 160, u.sample.vel = {5, 0, 0}, u.view.allied = true;
	air[0].view.pos = {1270, 200, 0};
	air[1].view.pos = {1290, 200, 0};
	air[2].view.pos = {1270, 200, 1130};     // 1700 away at the side of the view, no deeper than the first
	EmitContrails(rig.s, rig.At(6), e, Views(air));
	KT1_CHECK_EQ(rig.s.tails.size(), 2u);
	KT1_CHECK_EQ(rig.s.tails[0].unit, 1);
	KT1_CHECK_EQ(rig.s.tails[1].unit, 3);
	rig.config.trails.contrail_view_width = 0.0f;                     // off: by camera distance, as before
	EmitContrails(rig.s, rig.At(12), e, Views(air));
	KT1_CHECK_EQ(rig.s.tails.size(), 1u);
}

KT1_CASE("UFXW-EXHAUST-VIEW-WIDTH", "the exhaust cutoff goes by the width of the view at the aircraft's depth, not by its distance") {
	Rig rig(testCase, 30);
	Env e = rig.Ask();
	const float eye[3] = {0, 200, 0}, dir[3] = {1, 0, 0};
	e.viewWidth = KT1::Core::MeshDissolve::WidthRowOf(eye, dir, 0.5f);     // as wide as deep: 128 map units at 1024 elmos
	e.viewWidthKnown = true;
	std::vector<Seen> air{Seen(1, 100, 1010), Seen(2, 100, 1040), Seen(3, 100, 1500)};
	for (Seen& u : air) u.def.flags = Fx::UnitDefFlag::CanFly, u.def.speed = 160, u.sample.vel = {5, 0, 0}, u.view.allied = true;
	air[0].view.pos = {1010, 200, 0};
	air[1].view.pos = {1040, 200, 0};
	air[2].view.pos = {1010, 200, 1100};     // 1500 away at the side of the view, no deeper than the first
	EmitExhaust(rig.s, rig.At(6), e, Views(air));
	KT1_CHECK_EQ(rig.counters.exhaust, 2u);
}

KT1_CASE("UFXW-CONTRAIL-STAYS", "an aircraft that leaves top speed lays no more ribbon, and what it laid keeps its 1.5 s") {
	Rig rig(testCase, 30);
	const Env e = rig.Ask();
	std::vector<Seen> air{Seen(1, 100)};
	air[0].def.flags = Fx::UnitDefFlag::CanFly | Fx::UnitDefFlag::Contrail, air[0].def.speed = 160, air[0].view.allied = true;
	air[0].sample.vel = {5, 0, 0};
	EmitContrails(rig.s, rig.At(6), e, Views(air));
	air[0].view.pos.x += 15;
	EmitContrails(rig.s, rig.At(9), e, Views(air));
	KT1_CHECK_EQ(rig.s.contrails.used, 1);
	air[0].sample.vel = {3, 0, 0};
	EmitContrails(rig.s, rig.At(12), e, Views(air));
	KT1_CHECK_EQ(rig.s.tails.size(), 0u);
	KT1_CHECK_EQ(rig.s.contrails.used, 1);
	KT1_CHECK(Near(rig.s.contrails.slots[0].shape[2], 1.5f));
}

KT1_CASE("PORT-03-006-EXHAUST", "flying aircraft draw an exhaust glow behind the hull, larger with speed; landed ones none") {
	Rig rig(testCase, 30);
	const Env e = rig.Ask();
	std::vector<Seen> air{Seen(1, 100), Seen(2, 100), Seen(3, 100)};
	for (Seen& u : air) u.def.flags = Fx::UnitDefFlag::CanFly, u.view.pos.y = 50, u.view.radius = 10;
	air[0].sample.vel = {5, 0, 0};     // 150 elmos/s: full size
	air[1].sample.vel = {0, 0, 0};     // hovering: idle glow
	air[2].view.pos.y = 1;             // landed
	EmitExhaust(rig.s, rig.At(6), e, Views(air));
	KT1_CHECK_EQ(rig.counters.exhaust, 2u);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 2u);
	const auto& fast = rig.P(Pool::Glow).slots[0];
	const auto& idle = rig.P(Pool::Glow).slots[1];
	KT1_CHECK(Near(fast.posBirth[0], 100 - 8, 0.01f));     // 0.8 of the radius behind, along the motion
	KT1_CHECK(fast.shape[0] > idle.shape[0]);
}

KT1_CASE("UFXW-PIECE-PLACE", "a piece's smoke starts where the step began: the sample's place less one step of flight") {
	Rig rig(testCase, 30);
	const Env e = rig.Ask();
	std::vector<Fx::ShotSample> pieces(1);
	pieces[0].piece = 1, pieces[0].seen = 1, pieces[0].pos = {40, 50, 0}, pieces[0].vel = {40, 0, 0};
	const std::vector<int32_t> ids{3};
	EmitPieceTrails(rig.s, rig.At(0), e, pieces, ids);
	KT1_CHECK_EQ(rig.Added(Pool::Smoke), 1u);
	const auto& smoke = rig.P(Pool::Smoke).slots[0];
	KT1_CHECK(smoke.posBirth[0] < 20.0f);     // about the start (0), well short of the end (40)
}

KT1_RATE_CASE("UFXW-CRATER", "a crater on dry ground under the cap, marks gone from the oldest end when their time is up") {
	Rig rig(testCase, testCase.StepsPerSecond());
	rig.scene.groundY = 20;
	const Env e = rig.Ask();
	DecalOut out;
	OnBlast(rig.s, rig.At(5), e, At(Fx::BlastClass::Artillery, 100, 20), {}, out);
	KT1_CHECK_EQ(out.wanted.size(), size_t(1));
	const auto& r = out.wanted[0].request;
	KT1_CHECK(r.kind == MarkKind::Crater && r.normalMap == 1 && Near(r.halfX, 34) && Near(r.alphaFalloff, 1.0f / 120, 1e-6f));
	KT1_CHECK(std::string(r.texture) == "fx_crater_meadow_1" || std::string(r.texture) == "fx_crater_meadow_2");
	OnBlast(rig.s, rig.At(5), e, At(Fx::BlastClass::Artillery, 100, -5), {}, out);
	OnBlast(rig.s, rig.At(5), e, At(Fx::BlastClass::Artillery, 100, 20, 25), {}, out);
	OnBlast(rig.s, rig.At(5), e, At(Fx::BlastClass::TankShell, 100, 20), {}, out);
	KT1_CHECK_EQ(out.wanted.size(), size_t(1));
	KT1_CHECK_EQ(rig.counters.craterWater, 1u);
	KT1_CHECK_EQ(rig.counters.craterAir, 1u);
	rig.s.craters[0].decal = 11;
	const int32_t end = 5 + KT1::Core::Rate::Steps(120.0f);
	ExpireCraters(rig.s, rig.At(end - 1), out);
	KT1_CHECK_EQ(rig.s.craters.size(), size_t(1));
	ExpireCraters(rig.s, rig.At(end), out);
	KT1_CHECK(rig.s.craters.empty());
	KT1_CHECK(out.removed.size() == 1 && out.removed[0] == 11);
}

KT1_CASE("UFXW-CRATER-CAP", "over the cap the oldest mark goes; a death leaves none while the criteria effects mark it") {
	Rig rig(testCase, 30);
	rig.config.crater_caps = {{0, 0}, {1, 2}};
	rig.scene.groundY = 20;
	Env e = rig.Ask();
	DecalOut out;
	for (int i = 0; i < 3; i++) {
		OnBlast(rig.s, rig.At(i), e, At(Fx::BlastClass::Artillery, 100.0f * i, 20), {}, out);
		rig.s.craters.back().decal = 20 + i;
	}
	KT1_CHECK_EQ(rig.s.craters.size(), size_t(2));
	KT1_CHECK(out.removed.size() == 1 && out.removed[0] == 20);
	KT1_CHECK_EQ(out.wanted.back().ring, 1);
	e.criteriaDeaths = true;
	OnBlast(rig.s, rig.At(9), e, At(Fx::BlastClass::BuildingDeath, 0, 20), {}, out);
	KT1_CHECK_EQ(rig.counters.craters, 3u);
}

KT1_RATE_CASE("UFXW-IGNITION", "accepted fire needs no blast, shares the latch and respects sight and feature reuse") {
	Rig rig(testCase, testCase.StepsPerSecond());
	const Env e = rig.Ask();
	DecalOut out;
	std::vector<BurnCandidate> plants{{5, 3, {10, 0, 10}, 40, 0}};
	rig.scene.sees = false;
	OnPlantFire(rig.s, rig.At(0), e, plants[0]);
	KT1_CHECK(rig.s.burning.empty() && rig.s.burnt.empty());
	rig.scene.sees = true;
	OnPlantFire(rig.s, rig.At(1), e, plants[0]);
	EmitTrees(rig.s, rig.At(1), e, out);
	KT1_CHECK_EQ(rig.counters.treesLit, 1u);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 3u);
	KT1_CHECK_EQ(rig.Added(Pool::Smoke), 3u);
	KT1_CHECK(out.wanted.empty());
	OnPlantFire(rig.s, rig.At(2), e, plants[0]);
	OnBlast(rig.s, rig.At(2), e, At(Fx::BlastClass::TankShell, 0, -1), plants, out);
	KT1_CHECK_EQ(rig.counters.treesLit, 1u);
	plants[0].serial = 1;
	OnBlast(rig.s, rig.At(3), e, At(Fx::BlastClass::TankShell, 0, -1), plants, out);
	OnPlantFire(rig.s, rig.At(3), e, plants[0]);
	KT1_CHECK_EQ(rig.counters.treesLit, 2u);
	KT1_CHECK_EQ(rig.s.burning.size(), size_t(1));
	FeatureGone(rig.s, 5);
	KT1_CHECK(rig.s.burning.empty() && rig.s.burnt.empty());
}

KT1_RATE_CASE("UFXW-TREES", "a blast lights each plant once; it burns, leaves a ring and smoulders ten seconds") {
	Rig rig(testCase, testCase.StepsPerSecond());
	const Env e = rig.Ask();
	DecalOut out;
	const std::vector<BurnCandidate> plants{{5, 3, {10, 0, 10}, 40}, {6, 0, {20, 0, 10}, 40}};
	OnBlast(rig.s, rig.At(0), e, At(Fx::BlastClass::TankShell, 0, -1), plants, out);
	OnBlast(rig.s, rig.At(1), e, At(Fx::BlastClass::TankShell, 0, -1), plants, out);
	KT1_CHECK_EQ(rig.counters.treesLit, 1u);
	const int32_t burn = StepOfTime(rig.s.burning[0].burn);
	KT1_CHECK(burn >= KT1::Core::Rate::Steps(8.0f) - 1 && burn <= KT1::Core::Rate::Steps(15.0f));
	EmitTrees(rig.s, rig.At(0), e, out);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 3u);
	KT1_CHECK_EQ(rig.Added(Pool::Smoke), 3u);
	const auto& flame = rig.P(Pool::Glow).slots[0];
	KT1_CHECK(flame.posBirth[1] >= 40 * 0.55f && flame.posBirth[1] <= 40 * 0.95f && Coloured(flame, 1.0f, 0.55f, 0.15f));
	KT1_CHECK(Near(std::hypot(flame.posBirth[0] - 10, flame.posBirth[2] - 10), 8 * 0.6f, 0.01f));
	for (int32_t step = 1; step <= burn; step++) EmitTrees(rig.s, rig.At(step), e, out);
	KT1_CHECK_EQ(out.wanted.size(), size_t(1));
	KT1_CHECK(Near(out.wanted[0].request.halfX, 8 * 2.2f) && Near(out.wanted[0].request.alpha, 0.85f));
	const uint32_t flames = rig.Added(Pool::Glow);
	const int32_t ends = burn + KT1::Core::Rate::Steps(10.0f);
	for (int32_t step = burn + 1; step <= ends; step++) EmitTrees(rig.s, rig.At(step), e, out);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), flames);
	KT1_CHECK(rig.s.burning.empty());
	OnBlast(rig.s, rig.At(ends), e, At(Fx::BlastClass::TankShell, 0, -1), plants, out);
	KT1_CHECK_EQ(rig.counters.treesLit, 1u);
	FeatureGone(rig.s, 5);
	OnBlast(rig.s, rig.At(ends + 1), e, At(Fx::BlastClass::TankShell, 0, -1), plants, out);
	KT1_CHECK_EQ(rig.counters.treesLit, 2u);
}

KT1_CASE("UFXW-HEAVY", "a charged hit: flash, ring of 28 and a scorch; an XL beam: an end light and a tinted burn") {
	Rig rig(testCase, 30);
	rig.scene.groundY = 20;
	const Env e = rig.Ask();
	Fx::WeaponFx weapon;
	weapon.flags = Fx::WeaponFlag::Charged;
	weapon.tier = Fx::Tier::M;
	BlastIn in = At(Fx::BlastClass::SmallArms, 100, 20, 2);
	in.weapon = &weapon;
	DecalOut out;
	OnBlast(rig.s, rig.At(0), e, in, {}, out);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 29u);
	KT1_CHECK(Near(rig.P(Pool::Glow).slots[0].shape[0], 40 * 1.4f) && Coloured(rig.P(Pool::Glow).slots[0], 0.5f, 0.83f, 1.0f));
	KT1_CHECK(out.wanted.size() == 1 && Near(out.wanted[0].request.halfX, 34 * 1.4f));
	weapon.flags = Fx::WeaponFlag::XlBeam;
	OnBlast(rig.s, rig.At(0), e, in, {}, out);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 30u);
	KT1_CHECK(out.wanted.size() == 2 && Near(out.wanted[1].request.halfX, 30));
	KT1_CHECK(Near(out.wanted[1].request.tint[0], 0.5f * 0.6f + 0.4f) && Near(out.wanted[1].request.tint[3], 0.5f));
}

KT1_CASE("UFXW-WRECK", "a new unit wreck is scorched unless the criteria effects mark the death") {
	Rig rig(testCase, 30);
	Env e = rig.Ask();
	DecalOut out;
	OnUnitWreck(rig.s, rig.At(0), e, {1, 0, 1}, 20, out);
	KT1_CHECK(out.wanted.size() == 1 && Near(out.wanted[0].request.halfX, 20 * 0.8f * 2.2f));
	e.criteriaDeaths = true;
	OnUnitWreck(rig.s, rig.At(0), e, {1, 0, 1}, 20, out);
	KT1_CHECK_EQ(out.wanted.size(), size_t(1));
	KT1_CHECK_EQ(rig.counters.unitWrecks, 2u);
}

KT1_CASE("UFXW-HEADER", "the header's functions emit with every switch open, and ask nothing of the caller") {
	Rig rig(testCase, 30);
	std::vector<Seen> units{Seen(1, 20)};
	PollDamage(rig.s, rig.At(0), Views(units));
	EmitDamage(rig.s, rig.At(0));
	KT1_CHECK_EQ(rig.Added(Pool::Smoke), 2u);   // both populated damage steps contribute
	KT1_CHECK_EQ(rig.Added(Pool::SpriteFire), 1u);
	std::vector<MarkAsk> marks;
	std::vector<int32_t> craters;
	Frame f = rig.At(0);
	f.fullView = true;
	OnBlast(rig.s, f, At(Fx::BlastClass::Artillery, 10, 20), {}, marks, craters);
	KT1_CHECK(craters.size() == 1 && marks.empty());
	const float rgb[3] = {0.1f, 0.2f, 0.3f};
	Footfall(rig.s, f, {0, 1, 0}, 1, Fx::SizeBucket::S, 2, 1, rgb);
	KT1_CHECK(Coloured(rig.P(Pool::Smoke).slots[2], 0.1f, 0.2f, 0.3f));
}

KT1_CASE("UFXW-REPEAT", "the same scene emits the same particles twice") {
	Rig a(testCase, 30), b(testCase, 30);
	for (Rig* rig : {&a, &b}) {
		std::vector<Seen> units{Seen(1, 20), Seen(2, 50)};
		const Env e = rig->Ask();
		for (Seen& u : units) rig->scene.units[u.view.unit] = Now(u);
		PollDamage(rig->s, rig->At(0), e, Views(units));
		for (int32_t step = 0; step < 60; step++) EmitDamage(rig->s, rig->At(step), e);
	}
	KT1_CHECK_EQ(a.Total(), b.Total());
	for (int i = 0; i < int(Pool::Count); i++)
		for (int k = 0; k < a.s.pools[i].used; k++)
			KT1_CHECK_EQ(a.s.pools[i].slots[k].posBirth[0], b.s.pools[i].slots[k].posBirth[0]);
}

KT1_CASE("FX-COMBO-GATES", "the contrail ribbon keeps every gate: listed contrail, fuel, top speed; the flag bits stay distinct") {
	static_assert(Fx::UnitDefFlag::Contrail != Fx::UnitDefFlag::Submarine);
	static_assert((Fx::UnitDefFlag::Contrail & (Fx::UnitDefFlag::Submarine | Fx::UnitDefFlag::AnimatedDeath | Fx::UnitDefFlag::TreadMarks)) == 0);
	Rig rig(testCase, 30);
	const Env e = rig.Ask();
	Fx::ContrailSample bones;
	bones.count = 1;
	bones.point[0] = {95, 200, 50};
	std::vector<Seen> air{Seen(1, 100), Seen(2, 100), Seen(3, 100), Seen(4, 100)};
	for (Seen& u : air) {
		u.def.flags = Fx::UnitDefFlag::CanFly | Fx::UnitDefFlag::Contrail;
		u.def.speed = 160;
		u.view.pos = {100, 200, 50};
		u.sample.pos = {100, 200, 50};
		u.sample.vel = {5, 0, 0};     // 150 of 160 elmos/s
		u.view.allied = true;
	}
	air[1].sample.flags |= Fx::UnitFlag::NoFuel;
	air[2].def.flags = Fx::UnitDefFlag::CanFly | Fx::UnitDefFlag::Submarine;     // bit 11 is not the contrail
	air[3].def.speed = 300;                                                     // far below its top speed
	std::vector<SeenUnit> v = Views(air);
	for (SeenUnit& u : v) u.contrail = &bones;
	EmitContrails(rig.s, rig.At(6), e, v);
	for (Seen& u : air) u.sample.pos.x += 9;
	bones.point[0].x += 9;
	for (SeenUnit& u : v) u.pos.x += 9;
	EmitContrails(rig.s, rig.At(9), e, v);
	KT1_CHECK_EQ(rig.s.tails.size(), 1u);
	KT1_CHECK_EQ(rig.s.tails[0].unit, 1);
	KT1_CHECK_EQ(rig.s.contrails.used, 1);
}

KT1_CASE("UFXW-TRAIL-LOD", "contrails and exhaust stop at their own LOD cutoffs (160 and 128 map units), not the shared detail bands") {
	Rig rig(testCase, 30);
	const Env e = rig.Ask();
	const TrailRules& t = rig.config.trails;
	KT1_CHECK(t.contrail_lod == 1280.0f && t.exhaust_lod == 1024.0f);
	std::vector<Seen> air{Seen(1, 100, 1000), Seen(2, 100, 1200), Seen(3, 100, 1300)};
	for (Seen& u : air) {
		u.def.flags = Fx::UnitDefFlag::CanFly | Fx::UnitDefFlag::Contrail;
		u.def.speed = 160;
		u.view.pos.y = 200;
		u.view.allied = true;
		u.sample.vel = {5, 0, 0};
	}
	EmitContrails(rig.s, rig.At(6), e, Views(air));
	EmitExhaust(rig.s, rig.At(6), e, Views(air));
	KT1_CHECK_EQ(rig.counters.contrail, 2u);     // 1000 and 1200 within 1280
	KT1_CHECK_EQ(rig.counters.exhaust, 1u);      // only 1000 within 1024
}

KT1_CASE("PORT-03-006-EXHAUST-BEAMS", "a def with exhaust bones beams from them: cruise when fast, idle when slow, each only if flagged") {
	Rig rig(testCase, 30);
	Env e = rig.Ask();
	static int32_t flagsOf = 0;
	e.world.exhaust = [](void*, int32_t, int32_t index, Vec3& out, int32_t& flags) {
		if (index >= 0 && index < 2) { out = {10.0f * (index + 1), 50.0f, 0.0f}; flags = flagsOf; }
		return 2;
	};
	std::vector<Seen> air{Seen(1, 100)};
	air[0].def.flags = Fx::UnitDefFlag::CanFly, air[0].view.pos.y = 50, air[0].view.radius = 10;
	air[0].sample.vel = {5, 0, 0};
	flagsOf = EXHAUST_CRUISE;
	EmitExhaust(rig.s, rig.At(6), e, Views(air));
	const uint32_t cruise = rig.Added(Pool::Glow);
	KT1_CHECK(cruise >= 2u);                         // one flame per bone
	air[0].sample.vel = {0, 0, 0};
	EmitExhaust(rig.s, rig.At(12), e, Views(air));   // idle while the bones only flag cruise: nothing more
	KT1_CHECK_EQ(rig.Added(Pool::Glow), cruise);
	flagsOf = EXHAUST_IDLE;
	EmitExhaust(rig.s, rig.At(18), e, Views(air));
	KT1_CHECK(rig.Added(Pool::Glow) > cruise);
}
