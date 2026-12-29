/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// M014: the glow under the Grey and Hadean hover units that have one.

#include <string_view>

#include "Game/KT1/Test/UnitFx/UnitFxTestRig.h"

using namespace UnitFxTest;

namespace {

struct GlowScene {
	Rig rig;
	Env env;
	std::vector<Seen> units{Seen(0, 100)};
	int32_t step = 0;

	explicit GlowScene(KT1::Test::Case& testCase) : rig(testCase, testCase.StepsPerSecond()), env(rig.Ask()) { units[0].view.pos.y = 2; }

	void Set(std::string_view name, Faction faction) {
		auto& def = units[0].def;
		def.name[name.copy(def.name, sizeof(def.name) - 1)] = '\0';
		def.faction = faction;
	}

	uint32_t Pulse(float age = 0) {
		const uint32_t before = rig.Added(Pool::HoverGlow);
		EmitHoverGlow(rig.s, rig.At(step), env, Views(units), age);
		step += KT1::Core::Rate::Every(0.1f);
		return rig.Added(Pool::HoverGlow) - before;
	}
};

} // namespace

KT1_RATE_CASE("UFXW-HOVER-GLOW", "a listed hover unit glows at rest and moving, on its own layers only, and the glow rides with it") {
	GlowScene c(testCase);
	Seen& unit = c.units[0];
	const float hz = static_cast<float>(testCase.StepsPerSecond());
	c.Set("t1_land_tank_y", Faction::Grey);
	KT1_CHECK_EQ(c.Pulse(), 1u);
	unit.sample.vel = {30 / hz, 0, 0};
	KT1_CHECK_EQ(c.Pulse(0.02f), 1u);
	const auto& p = c.rig.P(Pool::HoverGlow).slots[1];
	KT1_CHECK(Near(p.velLife[0], 30, 0.01f) && Near(p.posBirth[0], -0.6f, 0.01f) && Near(p.posBirth[1], 1.5f, 0.01f));
	unit.view.groundY = -20;
	KT1_CHECK_EQ(c.Pulse(), 0u);              // this one has none over water
	c.Set("t2_hover_tank_y", Faction::Grey);
	KT1_CHECK_EQ(c.Pulse(), 1u);
	c.Set("t1_eng_z", Faction::Hadean);
	KT1_CHECK_EQ(c.Pulse(), 1u);
	unit.view.groundY = 0;
	KT1_CHECK_EQ(c.Pulse(), 1u);
	KT1_CHECK_EQ(c.rig.Total(), 5u);
}

KT1_RATE_CASE("UFXW-HOVER-GLOW-OFF", "none for other units, nor while built, carried, dead, unseen, cloaked to an enemy, far or switched off") {
	GlowScene c(testCase);
	Seen& unit = c.units[0];
	c.Set("t1_eng_a", Faction::Human);
	KT1_CHECK_EQ(c.Pulse(), 0u);
	c.Set("t2_land_tank_y", Faction::Grey);
	KT1_CHECK_EQ(c.Pulse(), 0u);
	c.Set("t1_eng_y", Faction::Grey);
	KT1_CHECK_EQ(c.Pulse(), 1u);
	for (const auto block : {Fx::UnitFlag::BeingBuilt, Fx::UnitFlag::Carried, Fx::UnitFlag::Dead, Fx::UnitFlag::Cloaked}) {
		unit.sample.flags = Fx::UnitFlag::Active | block;
		KT1_CHECK_EQ(c.Pulse(), 0u);
	}
	unit.sample.flags = Fx::UnitFlag::Active;
	unit.view.visible = false;
	KT1_CHECK_EQ(c.Pulse(), 0u);
	unit.view.visible = true;
	unit.view.dist = 700;
	KT1_CHECK_EQ(c.Pulse(), 0u);
	unit.view.dist = 100;
	c.env.gates.why[static_cast<size_t>(Gate::Ambient)] = Why::Switch;
	KT1_CHECK_EQ(c.Pulse(), 0u);
}
