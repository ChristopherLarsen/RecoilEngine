/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Original KT1 muster gate pads, their draw classification and ambient limits.

#include "Game/KT1/Core/FxEvents/FxDefsPlan.h"
#include "Game/KT1/Test/UnitFx/UnitFxTestRig.h"

using namespace UnitFxTest;

namespace {

struct GateModel {
	const char* code;
	const char* model;
	Faction faction;
	float pad;
	uint32_t lights;
	float alpha;
};

constexpr GateModel MODELS[] = {
	{"T3-GATE-A", "t3_gate_a", Faction::Human, 4.46f, 2, 0.48f},
	{"T3-GATE-X", "t3_gate_x", Faction::Arachnid, 0.36f, 4, 0.28f},
	{"T3-GATE-Y", "t3_gate_y", Faction::Grey, 3.04f, 2, 0.28f},
	{"T3-GATE-Z", "t3_gate_z", Faction::Hadean, 13.88f, 3, 0.34f},
};

Fx::UnitDefFx Sample(const GateModel& model, const char* art, bool jammer = false) {
	Fx::FxEventsConfig config;
	Fx::FxFacts facts;
	Fx::FxDefsPlan plan(config, facts, {}, {});
	Fx::FxUnitFacts gate;
	gate.building = true;
	gate.params = {{"eco_code", model.code}, {"art_model", art}};
	if (jammer) gate.params["spc_jam_radius"] = "10";
	return plan.SampleUnit(gate);
}

} // namespace

KT1_RATE_CASE("UFXG-PADS", "only matching final gates pulse, in faction colour above each pad at either rate") {
	for (const GateModel& model : MODELS) {
		Rig rig(testCase, testCase.StepsPerSecond());
		std::vector<Seen> units{Seen(0, 100)};
		Seen& gate = units.front();
		gate.def = Sample(model, model.model);
		gate.sample.front = {0, 0, 1};
		KT1_CHECK(gate.def.faction == model.faction && gate.def.ambient == Fx::AmbientKind::MusterGate);
		KT1_CHECK(Sample(model, "").ambient == Fx::AmbientKind::None);
		KT1_CHECK(Sample(model, model.model, true).ambient == Fx::AmbientKind::Jammer);
		for (const GateModel& other : MODELS)
			if (other.faction != model.faction) KT1_CHECK(Sample(model, other.model).ambient == Fx::AmbientKind::None);

		const Env e = rig.Ask();
		const int period = KT1::Core::Rate::Every(0.3f);
		PollAmbient(rig.s, rig.At(0), e, Views(units));
		for (int step = 0; step < period; ++step) EmitAmbient(rig.s, rig.At(step), e, Views(units));
		KT1_CHECK_EQ(rig.scene.asked, 1);
		KT1_CHECK_EQ(rig.Added(Pool::Glow), model.lights);
		const auto& slots = rig.P(Pool::Glow).slots;
		const auto colour = Energy(rig.At(0), model.faction);
		for (uint32_t i = 0; i < model.lights; ++i) {
			const auto& p = slots.at(i);
			KT1_CHECK(Coloured(p, colour.r, colour.g, colour.b));
			KT1_CHECK(p.posBirth[1] > gate.view.pos.y + model.pad);
			KT1_CHECK(Near(p.color[3], model.alpha) && Near(p.velLife[3], 0.54f));
			KT1_CHECK(Near(p.shape[0], 3.4f) && Near(p.shape[1], 1.5f));
			if (model.faction == Faction::Human) {
				KT1_CHECK(Near(p.posBirth[2], gate.view.pos.z + 4));
				const float top = p.posBirth[1] + p.velLife[1] * p.velLife[3];
				KT1_CHECK(p.velLife[1] > 0 && top < gate.view.pos.y + model.pad + 6.5f);
			}
		}
		gate.sample.front = {1, 0, 0};
		EmitAmbient(rig.s, rig.At(period), e, Views(units));
		KT1_CHECK_EQ(rig.counters.ambient, 2 * model.lights);
		KT1_CHECK_EQ(rig.Total(), 2 * model.lights);
		if (model.faction == Faction::Human) {
			KT1_CHECK(Near(slots.at(2).posBirth[0], gate.view.pos.x + 4));
			KT1_CHECK(Near(slots.at(2).posBirth[2], gate.view.pos.z));
			KT1_CHECK(Near(slots.at(1).posBirth[1] - slots.at(0).posBirth[1], 3.0f));
		}
		if (model.faction == Faction::Hadean)
			KT1_CHECK(Near(slots.at(0).posBirth[1], gate.view.pos.y + model.pad + 11));
		if (model.faction == Faction::Arachnid) {
			KT1_CHECK(Near(slots.at(0).posBirth[0], gate.view.pos.x - 9));
			KT1_CHECK(Near(slots.at(4).posBirth[2], gate.view.pos.z + 9));
			KT1_CHECK(slots.at(5).posBirth[1] > slots.at(1).posBirth[1]);
		}
	}
}

KT1_RATE_CASE("UFXG-LIMITS", "a polled pad rechecks visibility, activation, detail, switches and admission") {
	Rig rig(testCase, testCase.StepsPerSecond());
	std::vector<Seen> units{Seen(0, 100)};
	Seen& gate = units.front();
	gate.def = Sample(MODELS[0], MODELS[0].model);
	Env e = rig.Ask();
	const auto pulse = [&]() { EmitAmbient(rig.s, rig.At(0), e, Views(units)); };
	PollAmbient(rig.s, rig.At(0), e, Views(units));
	KT1_CHECK_EQ(rig.counters.ambUnits, 1u);
	gate.view.visible = false;
	pulse();
	gate.view.visible = true;
	gate.view.icon = true;
	pulse();
	gate.view.icon = false;
	gate.sample.build = 0.99f;
	pulse();
	gate.sample.build = 1;
	for (const auto block : {Fx::UnitFlag::Cloaked, Fx::UnitFlag::BeingBuilt, Fx::UnitFlag::Carried}) {
		gate.sample.flags = Fx::UnitFlag::Active | block;
		pulse();
	}
	gate.sample.flags = 0;
	pulse();
	gate.sample.flags = Fx::UnitFlag::Active;
	e.fullOpen = false;
	pulse();
	e.fullOpen = true;
	auto& why = e.gates.why[static_cast<size_t>(Gate::Ambient)];
	for (const Why reason : {Why::Switch, Why::EffectsOff, Why::Guard}) {
		why = reason;
		pulse();
	}
	KT1_CHECK_EQ(rig.scene.asked, 0);
	why = Why::Open;
	rig.scene.admits = false;
	pulse();
	KT1_CHECK_EQ(rig.scene.asked, 1);
	KT1_CHECK_EQ(rig.Total(), 0u);
	rig.scene.admits = true;
	pulse();
	KT1_CHECK_EQ(rig.Total(), 2u);
}

KT1_RATE_CASE("UFXG-CAP", "gate lights only take spare ambient slots and never run under guard") {
	Rig rig(testCase, testCase.StepsPerSecond());
	rig.config.ambient_caps = {{1.0f, 1}};
	Env e = rig.Ask();
	std::vector<Seen> units{Seen(0, 100, 20), Seen(1, 100, 100)};
	units[0].def = Sample(MODELS[0], MODELS[0].model);
	units[1].def.flags = Fx::UnitDefFlag::Building;
	units[1].def.ambient = Fx::AmbientKind::Extract;
	PollAmbient(rig.s, rig.At(0), e, Views(units));
	KT1_CHECK(rig.s.ambient.size() == 1 && rig.s.ambient.front() == 1);
	units.pop_back();
	e.gates.why[static_cast<size_t>(Gate::Ambient)] = Why::Guard;
	PollAmbient(rig.s, rig.At(0), e, Views(units));
	KT1_CHECK(rig.s.ambient.empty());
}
