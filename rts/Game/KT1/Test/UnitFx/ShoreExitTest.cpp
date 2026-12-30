/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 shore transitions, with the same movement pools as the other water cases.

#include <algorithm>

#include "Game/KT1/Test/UnitFx/UnitFxTestRig.h"

using namespace UnitFxTest;

namespace {

void SplashPools(Rig& rig) {
	KT1::FxDraw::ParticlePoolConfig cfg;
	cfg.max = 16;
	for (Pool p : {Pool::MoveSpray, Pool::MoveRipple})
		KT1::FxDraw::InitPool(PoolIn(rig.s, p), cfg);
	rig.config.move.ripple.every_s = 0.0f;
}

} // namespace

KT1_RATE_CASE("UFXW-MOVE-HOVER-REST", "shallow and deep hovering share the idle beat, with no dry or hidden births") {
	const int hz = testCase.StepsPerSecond();
	for (float y : {-30.0f, -4.0f, -2.0f, -0.01f, 0.0f, 2.0f}) {
		Rig rig(testCase, hz);
		KT1::FxDraw::ParticlePoolConfig cfg;
		cfg.max = 8;
		for (Pool p : {Pool::MoveRipple, Pool::MoveFoam, Pool::MoveSpray, Pool::MoveBow, Pool::MoveDust})
			KT1::FxDraw::InitPool(PoolIn(rig.s, p), cfg);
		rig.config.move.ripple.every_s = 2.0f;
		rig.config.move.ripple.life = 6.0f;
		rig.config.move.foam.every_s = 0.1f;
		const Env e = rig.Ask();
		Seen u(0, 100);
		u.def.loco = Fx::Locomotion::Hover;
		u.view.radius = 12;
		u.view.groundY = y;
		u.view.pos.y = 6;
		auto emit = [&](int i) { EmitMovement(rig.s, rig.At(i), e, {&u.Get(), 1}, i); };
		for (int i = 0; i < 4 * hz; ++i) emit(i);
		KT1_CHECK_EQ(rig.counters.moveRipple, y < 0 ? 2u : 0u);
		KT1_CHECK_EQ(rig.counters.moveDust, 0u);
		KT1_CHECK_EQ(rig.counters.moveSpray, 0u);
		KT1_CHECK_EQ(rig.counters.moveBow, 0u);
		KT1_CHECK_EQ(rig.counters.moveFoam, 0u);
		if (y >= 0) continue;
		u.sample.vel.x = 24.0f / hz;
		emit(4 * hz);
		KT1_CHECK_EQ(rig.counters.moveRipple, 2u);
		KT1_CHECK_EQ(rig.counters.moveFoam, 1u);
		u.sample.vel = {};
		u.view.visible = false;
		emit(6 * hz);
		u.view.visible = true;
		u.sample.flags |= Fx::UnitFlag::Carried;
		emit(8 * hz);
		u.sample.flags = Fx::UnitFlag::Active;
		rig.config.move.max_units = 0;
		emit(10 * hz);
		if (y >= -4.0f) {
			rig.config.move.max_units = 1;
			u.view.pos.y = -9.0f;
			emit(12 * hz);
			KT1_CHECK(rig.s.movers.empty());
		}
		KT1_CHECK_EQ(rig.counters.moveRipple, 2u);
	}
}

KT1_RATE_CASE("UFXW-SHORE-EXIT", "one burst at the observed shore edge, not at the earlier depth proxy") {
	const int hz = testCase.StepsPerSecond();
	for (bool heavy : {false, true}) {
		Rig rig(testCase, hz);
		SplashPools(rig);
		Env e = rig.Ask();
		Seen u(1, 100);
		const std::string_view name = heavy ? "t4_land_mega_a" : "t2_nav_dest_x";
		std::copy(name.begin(), name.end(), u.def.name);
		u.def.loco = heavy ? Fx::Locomotion::Treads : Fx::Locomotion::Legs;
		const auto from = ShoreFrom(u.def);
		KT1_CHECK(from == (heavy ? "seabed" : "water"));
		u.view.radius = 16;
		u.sample.vel.x = -14.0f / hz;
		for (int step = 0; step < 4; ++step) {
			const auto previous = u.sample;
			u.sample.pos.x += u.sample.vel.x;
			u.view.pos.x = u.sample.pos.x;
			u.view.groundY = heavy ? (step == 0 ? -8.1f : step == 1 ? -6.0f : -5.9f) : (step < 2 ? -8.1f : -8.0f);
			u.view.pos.y = heavy ? u.view.groundY : 0.0f;
			u.view.shore = ShoreOf(from, step < 2 ? from : "land", 0, step ? &previous : nullptr, u.sample);
			EmitMovement(rig.s, rig.At(step), e, {&u.Get(), 1}, step);
			KT1_CHECK_EQ(rig.counters.moveSpray, step < 2 ? 0u : 4u);
			KT1_CHECK_EQ(rig.counters.moveRipple, step < 2 ? 0u : 1u);
		}
	}
}

KT1_RATE_CASE("UFXW-SHORE-CUT", "no late or inferred exit after losing the unit, layer or lifetime") {
	Rig rig(testCase, testCase.StepsPerSecond());
	SplashPools(rig);
	Env e = rig.Ask();
	Seen u(1, 100);
	u.view.radius = 16;
	u.view.pos.y = 0;
	u.view.groundY = -8;
	u.sample.vel.x = 1;
	const auto prev = u.sample;
	KT1_CHECK(!ShoreTravel(&prev, u.sample));
	u.sample.pos.x = 100;
	KT1_CHECK(!ShoreTravel(&prev, u.sample));
	u.sample.pos.x = 1;
	KT1_CHECK(!ShoreTravel(nullptr, u.sample));
	KT1_CHECK(ShoreTravel(&prev, u.sample));
	u.sample.flags |= Fx::UnitFlag::Carried;
	KT1_CHECK(!ShoreTravel(&prev, u.sample));
	u.sample = prev;
	u.sample.pos.x = 1;
	KT1_CHECK(ShoreFrom(u.def).empty());
	KT1_CHECK(ShoreOf("water", "seabed", 0, &prev, u.sample).wetTeam < 0);
	const auto wet = ShoreOf("water", "water", 0, &prev, u.sample);
	const auto dry = ShoreOf("water", "land", 0, &prev, u.sample);
	auto emit = [&](int step, int drawn, ShoreSample sample) {
		u.view.shore = sample;
		EmitMovement(rig.s, rig.At(step), e, {&u.Get(), 1}, drawn);
	};
	emit(0, 0, dry);
	emit(1, 1, wet);
	emit(2, 2, ShoreOf("water", "land", 1, &prev, u.sample));
	emit(3, 3, wet);
	u.view.visible = false;
	emit(4, 4, dry);
	u.view.visible = true;
	emit(5, 5, dry);
	emit(6, 6, wet);
	emit(7, 8, dry);
	emit(8, 8, dry);
	emit(9, 9, wet);
	rig.config.move.max_units = 0;
	emit(10, 10, dry);
	rig.config.move.max_units = 1;
	emit(11, 11, dry);
	KT1_CHECK_EQ(rig.counters.moveSpray, 0u);
	KT1_CHECK_EQ(rig.counters.moveRipple, 0u);
	// Non-submarine depth crossings keep both directions of the old cue.
	u.view.pos.y = -12;
	emit(12, 12, {});
	u.view.pos.y = 0;
	emit(13, 13, {});
	KT1_CHECK_EQ(rig.counters.moveSpray, 8u);
	KT1_CHECK_EQ(rig.counters.moveRipple, 2u);
}

KT1_RATE_CASE("UFXW-SUB-RISE-RING", "a rise on an idle beat places one ring and preserves the next beat") {
	const int hz = testCase.StepsPerSecond();
	for (bool moving : {false, true}) {
		Rig rig(testCase, hz);
		SplashPools(rig);
		rig.config.move.ripple.every_s = 2.0f;
		KT1::FxDraw::ParticlePoolConfig cfg;
		cfg.max = 8;
		KT1::FxDraw::InitPool(PoolIn(rig.s, Pool::MoveFoam), cfg);
		rig.config.move.foam.every_s = 0.1f;
		const Env e = rig.Ask();
		Seen u(0, 100);
		u.def.flags |= Fx::UnitDefFlag::Submarine;
		u.view.groundY = -30;
		u.view.radius = 16;
		u.view.subTeam = 0;
		u.sample.pos.y = u.view.pos.y = -8.1f;
		if (moving) u.sample.vel.x = 24.0f / hz;
		const int edge = 2 * hz;
		EmitMovement(rig.s, rig.At(edge - 1), e, {&u.Get(), 1}, edge - 1);
		u.sample.pos.y = u.view.pos.y = -8.0f;
		EmitMovement(rig.s, rig.At(edge), e, {&u.Get(), 1}, edge);
		KT1_CHECK_EQ(rig.counters.moveSpray, 4u);
		KT1_CHECK_EQ(rig.counters.moveRipple, 1u);
		KT1_CHECK_EQ(rig.counters.moveFoam, moving ? 1u : 0u);
		u.sample.vel = {};
		for (int i = edge + 1; i <= 2 * edge; ++i)
			EmitMovement(rig.s, rig.At(i), e, {&u.Get(), 1}, i);
		KT1_CHECK_EQ(rig.counters.moveSpray, 4u);
		KT1_CHECK_EQ(rig.counters.moveRipple, 2u);
		u.sample.pos.y = u.view.pos.y = -8.1f;
		EmitMovement(rig.s, rig.At(2 * edge + 1), e, {&u.Get(), 1}, 2 * edge + 1);
		KT1_CHECK_EQ(rig.counters.moveSpray, 4u); // depth jitter alone is not a surface departure
		KT1_CHECK_EQ(rig.counters.moveRipple, 2u);
		rig.s.motion[0] = {};
		u.sample.pos.y = u.view.pos.y = 0;
		EmitMovement(rig.s, rig.At(2 * edge + 2), e, {&u.Get(), 1}, 2 * edge + 2);
		u.sample.pos.y = u.view.pos.y = -0.08f;
		EmitMovement(rig.s, rig.At(2 * edge + 3), e, {&u.Get(), 1}, 2 * edge + 3);
		KT1_CHECK_EQ(rig.counters.moveSpray, 8u);
		KT1_CHECK_EQ(rig.counters.moveRipple, 3u);
	}
}

KT1_RATE_CASE("UFXW-SUB-DIVE-EDGE", "a physical descent replaces the depth burst even on an idle beat") {
	const int hz = testCase.StepsPerSecond();
	Rig rig(testCase, hz);
	SplashPools(rig);
	rig.config.move.ripple.every_s = 2;
	const Env e = rig.Ask();
	Seen u(0, 100);
	u.def.flags |= Fx::UnitDefFlag::Submarine;
	u.view.subTeam = 0;
	u.view.groundY = -30;
	u.view.radius = 8.67f;
	const int edge = 2 * hz;
	auto emit = [&](int step, float committed, float drawn) {
		u.sample.pos.y = committed;
		u.view.pos.y = drawn;
		EmitMovement(rig.s, rig.At(step), e, {&u.Get(), 1}, step);
	};
	emit(edge - 2, 0, 0);
	emit(edge - 1, 0, -0.01f);  // draw interpolation alone is not evidence
	KT1_CHECK_EQ(rig.counters.moveSpray, 0u);
	emit(edge, -0.08f, 0);
	KT1_CHECK_EQ(rig.counters.moveSpray, 4u);
	KT1_CHECK_EQ(rig.counters.moveRipple, 1u);
	emit(edge + 1, -1, -1);
	emit(edge + 2, -8, -8);
	emit(edge + 3, -8.1f, -8.1f);
	emit(edge + 4, -12, -12);
	KT1_CHECK_EQ(rig.counters.moveSpray, 4u);
	KT1_CHECK_EQ(rig.counters.moveRipple, 1u);
}

KT1_RATE_CASE("UFXW-SUB-DIVE-CUT", "only a visible surface departure by the same lifetime can raise a dive splash") {
	Rig rig(testCase, testCase.StepsPerSecond());
	SplashPools(rig);
	const Env e = rig.Ask();
	Seen u(0, 100);
	u.def.flags |= Fx::UnitDefFlag::Submarine;
	u.view.groundY = -30;
	u.view.radius = 8.67f;
	u.view.subTeam = 0;
	auto emit = [&](int step, float y, int drawn = -1) {
		u.sample.pos.y = u.view.pos.y = y;
		EmitMovement(rig.s, rig.At(step), e, {&u.Get(), 1}, drawn < 0 ? step : drawn);
	};
	emit(0, -12);   // born submerged
	rig.s.motion[0] = {};
	emit(1, 0);
	u.view.visible = false;
	emit(2, -0.1f);
	u.view.visible = true;
	emit(3, -2);
	emit(4, -9);    // reacquired mid-dive, never replay at depth
	rig.s.motion[0] = {};
	emit(5, 0);
	++u.view.subSerial;
	emit(6, -1);
	emit(7, 0);
	++u.view.subTeam;
	emit(8, -1);
	emit(9, 0);
	u.view.subTeam = -1;  // no fresh sample
	emit(10, -1);
	u.view.subTeam = 1;
	emit(11, 0);
	rig.s.motion[0] = {};  // reload during descent
	emit(12, -1);
	emit(13, -9);
	KT1_CHECK_EQ(rig.counters.moveSpray, 0u);
	rig.s.motion[0] = {};
	emit(14, 0);
	emit(15, -1, 16);
	KT1_CHECK_EQ(rig.counters.moveSpray, 0u);
	emit(16, -1);
	emit(17, -4);
	emit(18, -1);
	emit(19, 0);    // defensive shallow reversal, no rise through depth
	KT1_CHECK_EQ(rig.counters.moveSpray, 4u);
	emit(20, -0.08f);
	KT1_CHECK_EQ(rig.counters.moveSpray, 8u);
	KT1_CHECK_EQ(rig.counters.moveRipple, 2u);
}

KT1_RATE_CASE("UFXW-GIANT-RISE", "the giant's surfacing effects start with the rise and run past the hull's break") {
	const int hz = testCase.StepsPerSecond();
	enum Mode { Giant, OtherSub, LateSight, Seabed };
	for (const Mode mode : {Giant, OtherSub, LateSight, Seabed}) {
		Rig rig(testCase, hz);
		KT1::FxDraw::ParticlePoolConfig cfg;
		cfg.max = 256;
		for (Pool p : {Pool::MoveSpray, Pool::MoveRipple, Pool::MoveBubble})
			KT1::FxDraw::InitPool(PoolIn(rig.s, p), cfg);
		MoveRules& move = rig.config.move;
		move.spray.every_s = 0.2f;
		move.spray.life = 1.56f;
		move.ripple.every_s = 2.0f;
		move.ripple.life = 6.0f;
		move.bubble.every_s = 0.0f;   // count only the rise's jets
		move.bubble.life = 2.5f;
		const Env e = rig.Ask();
		Seen u(0, 100);
		const std::string_view name = mode == OtherSub ? "t2_nav_sub_a" : "t4_nav_mega_a";
		std::copy(name.begin(), name.end(), u.def.name);
		u.def.flags |= Fx::UnitDefFlag::Submarine;
		u.view.groundY = -80;
		u.view.radius = 60;
		u.view.height = 34;
		u.view.subTeam = 0;
		const int start = 2 * hz, end = start + 14 * hz;
		uint32_t mostSprays = 0, mostRings = 0, early = 0, atBreak = 0, late = 0;
		for (int i = 0; i <= end; ++i) {
			const float t = static_cast<float>(i - start) / hz;
			u.sample.pos.y = u.view.pos.y = t <= 0 ? -28.8f : std::min(0.0f, -28.8f + 28.8f * t / 9.2f);
			u.sample.flags = Fx::UnitFlag::Active;
			if (mode != Seabed && t >= 0.0f && t < 9.2f) u.sample.flags |= Fx::UnitFlag::Surfacing;
			u.view.visible = mode != LateSight || t > 3.0f;
			const auto before = rig.counters;
			EmitMovement(rig.s, rig.At(i), e, {&u.Get(), 1}, i);
			const uint32_t sprays = rig.counters.moveSpray - before.moveSpray;
			mostSprays = std::max(mostSprays, sprays);
			mostRings = std::max(mostRings, rig.counters.moveRipple - before.moveRipple);
			if (t < 0.0f) {
				KT1_CHECK_EQ(rig.counters.moveBubble + rig.counters.moveSpray + rig.counters.moveRipple, 0u);
			}
			if (t < 1.3f) early += sprays;
			if (t > 4.0f && t < 5.0f) atBreak += sprays;
			if (t > 10.9f) late += sprays;
			if (mode == Giant && i == start + hz / 5) {
				KT1_CHECK(rig.counters.moveBubble > 0u);
			}
		}
		KT1_CHECK_EQ(mostRings, 1u);
		KT1_CHECK_EQ(early, 0u);
		KT1_CHECK_EQ(late, 0u);
		if (mode == Giant) {
			KT1_CHECK_EQ(mostSprays, 1u);   // spread over the rise, no second burst at the depth band
			KT1_CHECK(atBreak >= 4u);
			KT1_CHECK(rig.counters.moveSpray >= 46u && rig.counters.moveSpray <= 48u);
		} else {
			KT1_CHECK_EQ(rig.counters.moveSpray, 4u);   // the shared burst at the band
			KT1_CHECK_EQ(mostSprays, 4u);
			KT1_CHECK_EQ(rig.counters.moveBubble, 0u);
		}
	}
}
