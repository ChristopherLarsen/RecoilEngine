/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// L027. A production switch can be off with activation still on.

#include "Game/KT1/Core/FxEvents/FxSamplePlan.h"
#include "Game/KT1/Core/Toggles/ToggleCaps.h"
#include "Game/KT1/Test/UnitFx/UnitFxTestRig.h"

namespace {

using namespace UnitFxTest;
namespace TC = KT1::Core::Toggles;

KT1_RATE_CASE("UFXMEX-SWITCH", "an extractor stops between polls and resumes with its saved production setting") {
	Rig rig(testCase, testCase.StepsPerSecond());
	const Env e = rig.Ask();
	std::vector<Seen> units{Seen(0, 100)};
	auto& u = units.front();
	u.def.flags = Fx::UnitDefFlag::Building;
	u.def.ambient = Fx::AmbientKind::Extract;
	u.view.allied = true;
	rig.scene.units[0] = Now(u);
	const auto views = Views(units);
	KT1_CHECK(Fx::NeedOf(u.def).extractor);
	const auto cap = TC::Cap::Production;
	KT1_CHECK(TC::UpgradeLocked(cap, true) && TC::Working(0, cap));
	const auto stopped = TC::Set(0, cap, true); // production is inverted
	KT1_CHECK(!TC::Working(stopped, cap));
	PollAmbient(rig.s, rig.At(0), e, views);
	EmitAmbient(rig.s, rig.At(0), e, views);
	const auto active = rig.Total();
	KT1_CHECK(active > 0 && rig.scene.asked == 1);
	const auto period = rig.book.ambient[1].period;
	u.sample.flags = Fx::UnitFlag::Active | Fx::UnitFlag::ExtractorOff;
	EmitAmbient(rig.s, rig.At(period), e, views);
	KT1_CHECK(rig.Total() == active && rig.scene.asked == 1);
	PollAmbient(rig.s, rig.At(period), e, views);
	KT1_CHECK(rig.s.ambient.empty());
	u.sample.flags = Fx::UnitFlag::Active;
	PollAmbient(rig.s, rig.At(2 * period), e, views);
	EmitAmbient(rig.s, rig.At(2 * period), e, views);
	KT1_CHECK(rig.Total() == 2 * active && rig.scene.asked == 2);
	u.sample.flags = 0; // native activation still required
	EmitAmbient(rig.s, rig.At(3 * period), e, views);
	KT1_CHECK_EQ(rig.scene.asked, 2);
}

KT1_RATE_CASE("UFXMEX-PRIVACY", "off frees allied and guard slots without publishing switch state through hostile effects") {
	Rig rig(testCase, testCase.StepsPerSecond());
	rig.config.ambient_caps = {{1.0f, 1}};
	Env e = rig.Ask();
	std::vector<Seen> units{Seen(0, 100, 20), Seen(1, 100, 80)};
	for (auto& u : units) {
		u.def.flags = Fx::UnitDefFlag::Building;
		u.def.ambient = u.view.unit == 0 ? Fx::AmbientKind::Extract : Fx::AmbientKind::Power;
		u.view.allied = true;
		rig.scene.units[u.view.unit] = Now(u);
	}
	KT1_CHECK(!Fx::NeedOf(units[1].def).extractor);
	auto& mex = units[0];
	mex.sample.flags |= Fx::UnitFlag::ExtractorOff;
	const auto poll = [&]() { PollAmbient(rig.s, rig.At(0), e, Views(units)); };
	for (Why why : {Why::Open, Why::Guard}) {
		e.gates.why[size_t(Gate::Ambient)] = why;
		poll();
		KT1_CHECK(rig.s.ambient == std::vector<int32_t>{1});
	}
	e.gates.why[size_t(Gate::Ambient)] = Why::Open;
	mex.view.allied = false;
	rig.fullView = true;
	poll();
	KT1_CHECK(rig.s.ambient == std::vector<int32_t>{1});
	rig.fullView = false;
	poll();
	KT1_CHECK(rig.s.ambient == std::vector<int32_t>{0});
	mex.view.visible = false;
	EmitAmbient(rig.s, rig.At(0), e, Views(units));
	KT1_CHECK_EQ(rig.scene.asked, 0);
	mex.view.visible = true;
	EmitAmbient(rig.s, rig.At(0), e, Views(units));
	KT1_CHECK(rig.scene.asked == 1 && rig.Total() > 0);
}

} // namespace
