/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Per-unit ambient pulse telemetry, isolated from ordinary aggregate counters.

#include "Game/KT1/Host/Snapshot.h"
#include "Game/KT1/Test/UnitFx/UnitFxTestRig.h"

using namespace UnitFxTest;

KT1_CASE("UFXP-IDENTITY", "only a committed matching generation can supply an armed lane") {
	static KT1::Snapshot<int> units;
	units.Init(40);
	AmbientTrace trace;
	trace.identity = [](int32_t id) { return units.CurrentSerial(id); };
	KT1_CHECK(trace.Get(0, true) == nullptr);
	units.Begin(1);
	for (int i = 0; i < 40; ++i) units.Put(i, 0, 1);
	KT1_CHECK(units.CurrentSerial(0) == nullptr);
	units.Commit();
	KT1_CHECK(units.CurrentSerial(-1) == nullptr && units.CurrentSerial(40) == nullptr);
	for (int i = 0; i < 32; ++i) KT1_CHECK(trace.Get(i, true) != nullptr);
	KT1_CHECK(trace.Get(32, true) == nullptr);
	units.Begin(2);
	units.Put(0, 1, 2);
	KT1_CHECK(trace.Get(0) != nullptr);
	units.Commit();
	KT1_CHECK(trace.Get(0) == nullptr && trace.Get(1) == nullptr);
	KT1_CHECK(trace.Get(0) == nullptr);   // reusing the ID cannot restart a trace
	const auto* fresh = trace.Get(0, true);
	KT1_CHECK(fresh != nullptr && fresh->serial == 1 && fresh->actual == 0);
}

KT1_RATE_CASE("UFXP-PULSES", "unarmed, refused, full, successful, hidden and reset economy windows") {
	Rig rig(testCase, testCase.StepsPerSecond());
	std::vector<Seen> units{Seen(0, 100)};
	auto& gate = units.front();
	gate.def.flags = Fx::UnitDefFlag::Building;
	gate.def.ambient = Fx::AmbientKind::Power;
	gate.view.allied = true;
	rig.scene.units[0] = Now(gate);
	const Env e = rig.Ask();
	auto& trace = rig.counters.trace;
	static constexpr uint32_t serial = 7;
	trace.identity = [](int32_t) { return &serial; };
	const int period = rig.book.ambient[0].period;
	PollAmbient(rig.s, rig.At(0), e, Views(units));
	const auto pulse = [&](int n) { EmitAmbient(rig.s, rig.At(n * period), e, Views(units)); };
	pulse(0);
	KT1_CHECK(trace.lanes.empty() && rig.Total() == 3);
	auto* lane = trace.Get(0, true);
	KT1_CHECK(lane != nullptr);
	if (lane == nullptr) return;
	rig.scene.admits = false;
	pulse(1);
	KT1_CHECK(lane->eligible == 1 && !lane->admitted && lane->first == -1);
	rig.scene.admits = true;
	for (auto& pool : rig.s.pools) {
		pool.full = true;
		pool.fullUntil = 3 * KT1::Core::Rate::Seconds(period);
	}
	pulse(2);
	KT1_CHECK(lane->admitted == 1 && lane->actual == 0 && lane->last == -1);
	pulse(4);
	pulse(5);
	KT1_CHECK(lane->eligible == 4 && lane->admitted == 3 && lane->actual == 6);
	KT1_CHECK(lane->first == 4 * period && lane->last == 5 * period);
	gate.view.visible = false;
	pulse(6);
	gate.view.visible = true;
	gate.view.allied = false;
	pulse(7);
	KT1_CHECK(lane->eligible == 4 && lane->actual == 6);
	lane = trace.Get(0, true);
	KT1_CHECK(lane != nullptr && lane->eligible == 0 && lane->first == -1 && lane->last == -1);
	gate.view.allied = true;
	gate.def.ambient = Fx::AmbientKind::Extract;
	EmitAmbient(rig.s, rig.At(10 * rig.book.ambient[1].period), e, Views(units));
	KT1_CHECK(lane != nullptr && lane->admitted == 1 && lane->actual == 4);
}
