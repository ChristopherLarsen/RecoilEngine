/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// A007: the faint bows a working radar or omni sends from its mast.

#include "Game/KT1/Core/FxEvents/FxSamplePlan.h"
#include "Game/KT1/Test/TestIdent.h"
#include "Game/KT1/Test/UnitFx/UnitFxTestRig.h"

using namespace UnitFxTest;
using Fx::AmbientKind;

KT1_CASE("UFXW-RADAR-KIND", "radars and omnis have the look while either sensor reaches; sonars have none") {
	KT1_CHECK(Fx::AmbientKindOf("radar", false) == AmbientKind::Radar);
	KT1_CHECK_EQ(int(Fx::AmbientTierOf(AmbientKind::Radar, KT1::Test::Is("T3-BLD-OMNI"))), 0);
	KT1_CHECK(Fx::AmbientKindOf("none", false) == AmbientKind::None);
	Fx::UnitDefFx def;
	def.ambient = AmbientKind::Radar;
	KT1_CHECK(Fx::NeedOf(def).field == AmbientKind::Radar);
	KT1::Core::IntelCoverage::RingRadii reach{};
	KT1_CHECK(!Fx::FieldOff(AmbientKind::Radar, false, reach) && Fx::FieldOff(AmbientKind::Radar, true, reach));
	reach.sonar = 10;
	KT1_CHECK(Fx::FieldOff(AmbientKind::Radar, true, reach));
	reach.omni = 10;
	KT1_CHECK(!Fx::FieldOff(AmbientKind::Radar, true, reach));
	reach.omni = 0;
	reach.radar = 10;
	KT1_CHECK(!Fx::FieldOff(AmbientKind::Radar, true, reach));
}

KT1_RATE_CASE("UFXW-RADAR-SIGNAL", "one bow pair a second from the mast; none while off, unseen, unbuilt, an icon or guarded") {
	Rig rig(testCase, testCase.StepsPerSecond());
	std::vector<Seen> units{Seen(0, 100)};
	Seen& radar = units.front();
	radar.def.flags = Fx::UnitDefFlag::Building | Fx::UnitDefFlag::Immobile;
	radar.def.ambient = AmbientKind::Radar;
	radar.view.allied = true;
	Env e = rig.Ask();
	e.world.bone = [](void*, int32_t, int32_t pick, Vec3& out) { out = {1, 70, 2}; return pick < 0; };
	int32_t step = 0;
	const auto second = [&]() {
		const uint32_t before = rig.Added(Pool::Signal);
		PollAmbient(rig.s, rig.At(step), e, Views(units));
		for (int32_t i = 0; i < testCase.StepsPerSecond(); ++i) EmitAmbient(rig.s, rig.At(step++), e, Views(units));
		return rig.Added(Pool::Signal) - before;
	};
	KT1_CHECK_EQ(second(), 1u);
	KT1_CHECK_EQ(second(), 1u);
	KT1_CHECK_EQ(rig.Total(), 2u);
	const auto& bow = rig.P(Pool::Signal).slots[0];
	KT1_CHECK(Near(bow.posBirth[1], 70) && Near(bow.velLife[3], 7.7f) && bow.shape[1] > bow.shape[0] && Near(bow.color[3], 0.15f));
	radar.sample.flags = Fx::UnitFlag::Active | Fx::UnitFlag::FieldOff;
	KT1_CHECK_EQ(second(), 0u);
	radar.view.allied = false;     // an enemy in sight keeps the public look
	KT1_CHECK_EQ(second(), 1u);
	radar.view.visible = false;
	KT1_CHECK_EQ(second(), 0u);
	radar.view.visible = radar.view.allied = true;
	for (const auto block : {Fx::UnitFlag::BeingBuilt, Fx::UnitFlag::Dead}) {
		radar.sample.flags = Fx::UnitFlag::Active | block;
		KT1_CHECK_EQ(second(), 0u);
	}
	radar.sample.flags = Fx::UnitFlag::Active;
	radar.sample.build = 0.9f;
	KT1_CHECK_EQ(second(), 0u);
	radar.sample.build = 1;
	radar.view.icon = true;
	KT1_CHECK_EQ(second(), 0u);
	radar.view.icon = false;
	auto& why = e.gates.why[static_cast<size_t>(Gate::Ambient)];
	why = Why::Guard;
	KT1_CHECK_EQ(second(), 0u);
	why = Why::Open;
	KT1_CHECK_EQ(second(), 1u);
}
