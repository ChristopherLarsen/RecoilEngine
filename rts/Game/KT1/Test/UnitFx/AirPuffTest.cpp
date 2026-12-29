/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// M031: the mist or glow some aircraft leave at their nozzles while they travel.

#include <string_view>

#include "Game/KT1/Test/UnitFx/UnitFxTestRig.h"

using namespace UnitFxTest;

namespace {

struct PuffScene {
	Rig rig;
	Env env;
	std::vector<Seen> air{Seen(1, 100)};
	int32_t nozzles = 2;
	int step = 0;
	const float hz;

	explicit PuffScene(KT1::Test::Case& testCase)
		: rig(testCase, testCase.StepsPerSecond()), env(rig.Ask()), hz(static_cast<float>(testCase.StepsPerSecond())) {
		air.front().def.flags = Fx::UnitDefFlag::CanFly;
		air.front().view.pos.y = 50;
		env.world = {};
		env.world.ctx = &nozzles;
		// as the no-beam rows of the game: one bone listed, both beams off
		env.world.exhaust = [](void*, int32_t, int32_t, Vec3&, int32_t& flags) -> int32_t { flags = 0; return 1; };
		env.world.nozzles = [](void* ctx, int32_t, Vec3 (&out)[2]) -> int32_t {
			out[0] = {101, 50, 40};
			out[1] = {99, 50, 40};
			return *static_cast<int32_t*>(ctx);
		};
	}

	void Set(std::string_view name) {
		auto& def = air.front().def;
		def.name[name.copy(def.name, sizeof(def.name) - 1)] = '\0';
		def.speed = 80;
	}

	uint32_t Pulse(Pool pool, float x, float y = 0, float age = 0) {
		air.front().sample.vel = {x / hz, y / hz, 0};
		const auto before = rig.Added(pool);
		EmitExhaust(rig.s, rig.At(step), env, Views(air), age);
		step += KT1::Core::Rate::Every(rig.config.trails.exhaust_every_s);
		return rig.Added(pool) - before;
	}
};

} // namespace

KT1_RATE_CASE("UFXW-PUFF-MIST", "a Grey bomber in travel leaves still mist at both nozzles, none at rest or in lift") {
	PuffScene c(testCase);
	c.Set("t1_air_bomb_y");
	KT1_CHECK_EQ(c.Pulse(Pool::Smoke, 0), 0u);
	KT1_CHECK_EQ(c.Pulse(Pool::Smoke, 0, 80), 0u);
	KT1_CHECK_EQ(c.Pulse(Pool::Smoke, 80, 0, 0.01f), 4u);   // two at each
	const auto& slots = c.rig.P(Pool::Smoke).slots;
	const float half = 80 * c.rig.config.trails.exhaust_every_s * 0.5f;
	KT1_CHECK(Near(slots[1].posBirth[0], 100.2f, 0.01f) && Near(slots[3].posBirth[0], 98.2f, 0.01f));   // 0.01 s back along the path
	KT1_CHECK(Near(slots[0].posBirth[0], 100.2f - half, 0.01f));                                          // and halfway to the last ones
	KT1_CHECK(Near(slots[0].velLife[0], 0) && slots[0].shape[1] > slots[0].shape[0]);
	KT1_CHECK_EQ(c.rig.Added(Pool::Glow), 0u);
	c.air.front().view.pos.y = 0;
	KT1_CHECK_EQ(c.Pulse(Pool::Smoke, 80), 0u);
	c.air.front().view.pos.y = 50;
	c.air.front().view.visible = false;
	KT1_CHECK_EQ(c.Pulse(Pool::Smoke, 80), 0u);
	c.air.front().view.visible = true;
	c.air.front().sample.flags = Fx::UnitFlag::Carried;
	KT1_CHECK_EQ(c.Pulse(Pool::Smoke, 80), 0u);
}

KT1_RATE_CASE("UFXW-PUFF-GLOW", "a Hadean bomber's glow rides with its nozzle; aircraft without the effect get none") {
	PuffScene c(testCase);
	c.nozzles = 1;
	c.Set("t1_air_bomb_z");
	KT1_CHECK_EQ(c.Pulse(Pool::Glow, 0), 0u);
	KT1_CHECK_EQ(c.Pulse(Pool::Glow, 80), 1u);
	const auto& glow = c.rig.P(Pool::Glow).slots[0];
	KT1_CHECK(Near(glow.velLife[0], 80, 0.01f));
	KT1_CHECK(Near(glow.shape[0], 4.0f, 0.01f) && Near(glow.posBirth[0], 101 - 1.4f, 0.01f));   // wide enough to see, just behind the nozzle
	KT1_CHECK_EQ(c.rig.Added(Pool::Smoke), 0u);
	for (const std::string_view name : {"t1_air_bomb_a", "t1_air_scout_y", "t2_air_bomb_z", "t4_air_mega_z"}) {
		c.Set(name);
		KT1_CHECK_EQ(c.Pulse(Pool::Glow, 80), 0u);
		KT1_CHECK_EQ(c.rig.Added(Pool::Smoke), 0u);
	}
}
