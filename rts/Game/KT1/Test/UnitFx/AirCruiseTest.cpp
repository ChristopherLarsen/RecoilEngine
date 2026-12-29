/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// M029: the listed cruise-only VTOL nozzles must be reachable in level flight.

#include <string_view>

#include "Game/KT1/Test/UnitFx/UnitFxTestRig.h"

using namespace UnitFxTest;

namespace {

struct CruiseScene {
	Rig rig;
	Env env;
	std::vector<Seen> air{Seen(1, 100)};
	int32_t modes = EXHAUST_CRUISE;
	int step = 0;
	const float hz;

	explicit CruiseScene(KT1::Test::Case& testCase)
		: rig(testCase, testCase.StepsPerSecond()), env(rig.Ask()), hz(static_cast<float>(testCase.StepsPerSecond())) {
		air.front().def.flags = Fx::UnitDefFlag::CanFly;
		air.front().view.pos.y = 50;
		env.world = {};
		env.world.ctx = &modes;
		env.world.exhaust = [](void* ctx, int32_t, int32_t index, Vec3& point, int32_t& flags) -> int32_t {
			if (index == -1) return 2;
			if (index < 0 || index > 1) return 0;
			point = {index == 0 ? 105.98f : 94.02f, 59.895f, 32.56f};
			flags = *static_cast<int32_t*>(ctx);
			return 2;
		};
		Set("t4_air_mega_x", 72, EXHAUST_CRUISE);
	}

	void Set(std::string_view name, float top, int32_t flags) {
		auto& def = air.front().def;
		def.name[name.copy(def.name, sizeof(def.name) - 1)] = '\0';
		def.speed = top;
		modes = flags;
	}

	uint32_t Pulse(float x, float y = 0, float z = 0) {
		air.front().sample.vel = {x / hz, y / hz, z / hz};
		const auto before = rig.Added(Pool::Glow);
		EmitExhaust(rig.s, rig.At(step), env, Views(air));
		step += KT1::Core::Rate::Every(rig.config.trails.exhaust_every_s);
		return rig.Added(Pool::Glow) - before;
	}
};

} // namespace

KT1_RATE_CASE("UFXW-CRUISE-LEVEL", "the cruise-only VTOL beams at top ground speed, not on idle or vertical lift") {
	CruiseScene c(testCase);
	KT1_CHECK_EQ(c.Pulse(0), 0u);
	KT1_CHECK_EQ(c.Pulse(0, 56), 0u);
	KT1_CHECK_EQ(c.Pulse(57.59f), 0u);
	KT1_CHECK_EQ(c.Pulse(57.60f), 0u);
	KT1_CHECK_EQ(c.Pulse(57.61f), 2u);
	KT1_CHECK_EQ(c.Pulse(0, 0, -72), 2u);
	const auto& slots = c.rig.P(Pool::Glow).slots;
	KT1_CHECK(Near(slots[2].posBirth[0], 105.98f) && Near(slots[3].posBirth[0], 94.02f));
	KT1_CHECK(Near(slots[2].velLife[2], -72) && Near(slots[3].velLife[2], -72));
	KT1_CHECK_EQ(c.Pulse(72, 21), 2u);
	KT1_CHECK_EQ(c.Pulse(75), 2u);
	KT1_CHECK_EQ(c.Pulse(0), 0u);
	c.air.front().view.pos.y = 0;
	KT1_CHECK_EQ(c.Pulse(72), 0u);
	c.air.front().view.pos.y = 50;
	for (const auto flag: {Fx::UnitFlag::BeingBuilt, Fx::UnitFlag::Carried, Fx::UnitFlag::NoFuel}) {
		c.air.front().sample.flags = flag;
		KT1_CHECK_EQ(c.Pulse(72), 0u);
	}
	c.air.front().sample.flags = Fx::UnitFlag::Active;
	c.air.front().view.visible = false;
	KT1_CHECK_EQ(c.Pulse(72), 0u);
	c.air.front().view.visible = true;
	c.rig.config.trails.max_exhaust = 0;
	KT1_CHECK_EQ(c.Pulse(72), 0u);
}

KT1_RATE_CASE("UFXW-CRUISE-ISOLATION", "other aircraft, disabled and dual sockets keep their previous gates") {
	CruiseScene c(testCase);
	c.Set("t1_air_bomb_a", 80, EXHAUST_CRUISE);
	KT1_CHECK_EQ(c.Pulse(72), 0u);
	KT1_CHECK_EQ(c.Pulse(75), 2u);
	c.Set("t1_air_scout_a", 152, 0);
	KT1_CHECK_EQ(c.Pulse(152), 0u);
	c.Set("other", 72, EXHAUST_CRUISE);
	KT1_CHECK_EQ(c.Pulse(72), 0u);
	c.Set("t4_air_mega_x", 0, EXHAUST_CRUISE);
	KT1_CHECK_EQ(c.Pulse(72), 0u);
	c.Set("t4_air_mega_x", 80, EXHAUST_CRUISE);
	KT1_CHECK_EQ(c.Pulse(72), 0u);
	c.Set("t4_air_mega_x", 72, 0);
	KT1_CHECK_EQ(c.Pulse(72), 0u);
	for (const std::string_view name: {"t4_air_mega_x", "t1_air_fight_a"}) {
		c.Set(name, name == "t4_air_mega_x" ? 72.0f : 120.0f, EXHAUST_IDLE | EXHAUST_CRUISE);
		const auto first = c.rig.Added(Pool::Glow);
		KT1_CHECK_EQ(c.Pulse(72), 2u);
		KT1_CHECK_EQ(c.Pulse(120), 2u);
		const auto& slots = c.rig.P(Pool::Glow).slots;
		KT1_CHECK(slots[first].shape[0] < slots[first + 2].shape[0]);
	}
}

KT1_RATE_CASE("UFXW-HEAVY-BANKS", "M032 movement banks require a flying heavy bomber and fuel") {
	CruiseScene c(testCase);
	c.Set("t4_air_mega_z", 144, FLIGHT_BANK);
	KT1_CHECK_EQ(c.Pulse(0), 0u);
	KT1_CHECK_EQ(c.Pulse(0, 144), 0u);
	KT1_CHECK_EQ(c.Pulse(144), 4u);
	const auto& slots = c.rig.P(Pool::Glow).slots;
	KT1_CHECK(Near(slots[0].posBirth[0], 105.98f) && Near(slots[2].posBirth[0], 94.02f));
	KT1_CHECK(Near(slots[0].velLife[0], 144) && Near(slots[2].velLife[0], 144));
	KT1_CHECK(slots[1].shape[1] > slots[1].shape[0]);
	for (const auto flag : {Fx::UnitFlag::BeingBuilt, Fx::UnitFlag::Carried, Fx::UnitFlag::NoFuel}) {
		c.air.front().sample.flags = flag;
		KT1_CHECK_EQ(c.Pulse(144), 0u);
	}
	c.air.front().sample.flags = Fx::UnitFlag::Active;
	c.air.front().view.pos.y = 0;
	KT1_CHECK_EQ(c.Pulse(144), 0u);
	c.air.front().view.pos.y = 50;
	c.air.front().view.visible = false;
	KT1_CHECK_EQ(c.Pulse(144), 0u);
	c.air.front().view.visible = true;
	c.Set("t4_air_mega_y", 144, FLIGHT_BANK);
	KT1_CHECK_EQ(c.Pulse(144), 0u);
	c.Set("t4_air_mega_z", 144, 0);
	KT1_CHECK_EQ(c.Pulse(144), 0u);
}
