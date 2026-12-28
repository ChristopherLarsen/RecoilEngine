/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Ambient eligibility follows the installed, powered field. The hostile look stays public.

#include "Game/KT1/Core/FxEvents/FxSamplePlan.h"
#include "Game/KT1/Core/IntelCoverage/CoverageState.h"
#include "Game/KT1/Test/UnitFx/UnitFxTestRig.h"

namespace {

using namespace UnitFxTest;
using Fx::AmbientKind;
namespace IC = KT1::Core::IntelCoverage;

KT1_CASE("UFXFIELD-REACH", "only eligible definitions ask for coverage and a disabled rule leaves activation in charge") {
	Fx::UnitDefFx def;
	for (AmbientKind kind : {AmbientKind::Power, AmbientKind::Extract, AmbientKind::MusterGate, AmbientKind::None}) {
		def.ambient = kind;
		KT1_CHECK(Fx::NeedOf(def).field == AmbientKind::None && !Fx::FieldOff(kind, true, {}));
	}
	for (AmbientKind kind : {AmbientKind::Jammer, AmbientKind::Stealth}) {
		def.ambient = kind;
		KT1_CHECK(Fx::NeedOf(def).field == kind);
		KT1_CHECK(!Fx::FieldOff(kind, false, {}) && Fx::FieldOff(kind, true, {}));
	}
	IC::Source source;
	const auto off = [&](AmbientKind kind, int owner, float fake) {
		return Fx::FieldOff(kind, true, source.Rings(owner, nullptr, fake));
	};
	KT1_CHECK(!off(AmbientKind::Jammer, 1, 12) && off(AmbientKind::Stealth, 1, 12)); // JamHides off
	for (auto band : {IC::STEALTH_RADAR, IC::STEALTH_SONAR, IC::JAM_FIELD}) {
		const auto kind = band == IC::JAM_FIELD ? AmbientKind::Jammer : AmbientKind::Stealth;
		source.Resize(band, 20);
		auto& field = source.field[band - IC::FIELD0];
		field.has = field.live = field.pc.placed = true;
		field.pc.a = 1;
		field.dr = 10; // reduced but still powered
		KT1_CHECK(!off(kind, 1, 0) && off(kind, 2, 0)); // old stamp after transfer
		field.dr = 0;
		KT1_CHECK(off(kind, 1, 12)); // depleted, no fake fallback over an inactive counter field
		field.dr = 20;
		field.live = false;
		KT1_CHECK(off(kind, 1, 0));
	}
}

KT1_RATE_CASE("UFXFIELD-STALE", "loss of coverage after polling blocks the next birth before admission for both recipes") {
	for (AmbientKind kind : {AmbientKind::Jammer, AmbientKind::Stealth}) {
		Rig rig(testCase, testCase.StepsPerSecond());
		std::vector<Seen> units{Seen(0, 100)};
		auto& u = units.front();
		u.def.ambient = kind;
		u.view.allied = true;
		rig.scene.units[0] = Now(u);
		const auto views = Views(units);
		const Env e = rig.Ask();
		const auto beat = rig.At(0);
		PollAmbient(rig.s, beat, e, views);
		KT1_CHECK_EQ(rig.s.ambient.size(), 1u);
		u.sample.flags |= Fx::UnitFlag::FieldOff;
		EmitAmbient(rig.s, beat, e, views);
		KT1_CHECK(rig.scene.asked == 0 && rig.Total() == 0);
		u.sample.flags = Fx::UnitFlag::Active;
		rig.scene.admits = false;
		EmitAmbient(rig.s, beat, e, views);
		KT1_CHECK(rig.scene.asked == 1 && rig.Total() == 0);
		rig.scene.admits = true;
		EmitAmbient(rig.s, beat, e, views);
		KT1_CHECK(rig.scene.asked == 2 && rig.Total() > 0);
	}
}

KT1_CASE("UFXFIELD-VIEW", "a private off state frees allied slots only, with hostile LOS, cloak and guard unchanged") {
	Rig rig(testCase, 30);
	rig.config.ambient_caps = {{1.0f, 1}};
	std::vector<Seen> units{Seen(0, 100, 20), Seen(1, 100, 80)};
	for (auto& u : units) {
		u.def.ambient = AmbientKind::Jammer;
		u.view.allied = true;
		rig.scene.units[u.view.unit] = Now(u);
	}
	auto& near = units.front();
	near.sample.flags |= Fx::UnitFlag::FieldOff;
	Env e = rig.Ask();
	const auto poll = [&]() { PollAmbient(rig.s, rig.At(0), e, Views(units)); };
	poll();
	KT1_CHECK(rig.s.ambient == std::vector<int32_t>{1});
	near.view.allied = false;
	rig.fullView = true;
	poll();
	KT1_CHECK(rig.s.ambient == std::vector<int32_t>{1});
	rig.fullView = false;
	poll();
	KT1_CHECK(rig.s.ambient == std::vector<int32_t>{0});
	near.view.visible = false;
	EmitAmbient(rig.s, rig.At(0), e, Views(units));
	near.view.visible = true;
	near.sample.flags |= Fx::UnitFlag::Cloaked;
	EmitAmbient(rig.s, rig.At(0), e, Views(units));
	KT1_CHECK_EQ(rig.scene.asked, 0);
	near.sample.flags = Fx::UnitFlag::Active | Fx::UnitFlag::FieldOff;
	EmitAmbient(rig.s, rig.At(0), e, Views(units));
	KT1_CHECK(rig.scene.asked == 1 && rig.Total() > 0);
	e.gates.why[size_t(Gate::Ambient)] = Why::Guard;
	poll();
	KT1_CHECK(rig.s.ambient.empty());
}

} // namespace
