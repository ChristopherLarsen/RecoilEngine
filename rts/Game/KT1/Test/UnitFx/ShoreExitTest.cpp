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
	// An ordinary submarine keeps both directions of the old depth cue.
	u.view.pos.y = -12;
	emit(12, 12, {});
	u.view.pos.y = 0;
	emit(13, 13, {});
	KT1_CHECK_EQ(rig.counters.moveSpray, 8u);
	KT1_CHECK_EQ(rig.counters.moveRipple, 2u);
}
