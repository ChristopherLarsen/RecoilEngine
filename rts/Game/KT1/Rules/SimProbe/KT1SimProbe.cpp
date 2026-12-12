/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: SimProbe (version 1). The sim host's test system: it uses every part of the host and changes nothing in a
// game, except that it refuses one command id no unit has (game-build docs/engine/rules/simhost.md). In check mode that
// refusal only answers: the Lua twin refuses the same id and reports its answer, and the host compares the two. Its other
// validators only count and are registered with the switch on. In check mode it also tries one self-destruct order and one
// display event on the first unit: the host skips both (writes_skipped=2), or the game shows it.
//
// Replaces:   nothing. LuaRules/Gadgets/dev_kt1_simprobe.lua records the same things from the Lua call-ins in check mode
// Switch:     mod option kt1_simprobe: 0 off (default), 1 on, check (on, and the gadget compares both)
// Config:     none: the defaults in LoadConfig
//               deny_command     the command id its validator refuses (DESIGN 39990, a test id; 0: none)
//               report_every_s   seconds between [SIMPROBE] lines (DESIGN 10)
// Phases:     FrameStart (order 0): state from the events, and the check stream; the two later phases only count
// Events:     all
// State:      per unit: damage taken, unit events; both in the sync checksum (switch on)
// Display:    one [SIMPROBE] log line per report, through DisplayEvents
// Timer:      KT1::SimProbe
// Lua:        Spring.KT1.SimProbe.Take / Commands / State / Counts / DenyCommand (KT1SimProbeLua.cpp)
// Determinism: events in raise order; float sum in the order raised; no id walk outside DenseIndex::AscendingIds.

#include "Sim/Units/BuildInfo.h"
#include "KT1SimProbe.h"

#include <cstdio>

#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Host/AllowChain.h"
#include "Game/KT1/Host/DisplayEvents.h"
#include "Game/KT1/Host/KT1Trace.h"
#include "Game/KT1/Host/Phases.h"
#include "Game/KT1/Host/SyncState.h"
#include "Lua/LuaParser.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/Unit.h"

namespace KT1 {
namespace SimProbe {

using Core::SimHost::ALL_EVENTS;
using Core::SimHost::Event;
using Core::SimHost::Phase;

namespace {
constexpr size_t MAX_RECORDS = 1 << 20;   // DESIGN: check-mode records held for a gadget that does not take them
}

SimProbeRule::SimProbeRule() : Rule({"SimProbe", 1, true, "nothing (LuaRules/Gadgets/dev_kt1_simprobe.lua checks it)", false, true}) {}

void SimProbeRule::LoadConfig(const LuaTable& cfg) {
	denyCommand = cfg.GetInt("deny_command", 39990);
	reportEvery = Core::Rate::Every(cfg.GetFloat("report_every_s", 10.0f));
	state.Init(MAX_UNITS);
	RegisterPhases();
	RegisterValidators();
	SyncState::Add("SimProbe", "damage", state.units.index, state.damage);
	SyncState::Add("SimProbe", "events", state.units.index, state.events);
}

void SimProbeRule::RegisterPhases() {
	Phases::Add("SimProbe", Phase::FrameStart, 0, ALL_EVENTS, [this](const SimContext& c) { FrameStart(c); });
	for (const Phase p : {Phase::AfterUnits, Phase::FrameEnd})
		Phases::Add("SimProbe", p, 0, ALL_EVENTS, [this](const SimContext& c) { Count(c); });
}

void SimProbeRule::RegisterValidators() {
	const auto saw = [this](Veto v) { ++asked[static_cast<size_t>(v)]; };
	AllowChain::AddCommand("SimProbe", 0, [this, saw](const CUnit* u, const ::Command& c, int, bool, bool, Faked) {
		saw(Veto::Command);
		if (CheckMode()) {
			if (Traced()) TraceCommand(u->id, c.GetID());
			if (commands.size() < MAX_RECORDS) {
				commands.push_back(u->id);
				commands.push_back(c.GetID());
			} else {
				++dropped;
			}
		}
		return Core::SimProbe::Allows(denyCommand, c.GetID());
	});
	if (CheckMode()) return;   // the counting validators: the twin answers for the command validator only
	AllowChain::AddUnitCreation("SimProbe", 0, [saw](const UnitDef*, const CUnit*, const BuildInfo*, bool&, Faked) { saw(Veto::Creation); return true; });
	AllowChain::AddUnitTransfer("SimProbe", 0, [saw](const CUnit*, int, bool, Faked) { saw(Veto::Transfer); return true; });
	AllowChain::AddBuildStep("SimProbe", 0, [saw](const CUnit*, const CUnit*, float, Faked) { saw(Veto::BuildStep); return true; });
	AllowChain::AddCaptureStep("SimProbe", 0, [saw](const CUnit*, const CUnit*, float, Faked) { saw(Veto::CaptureStep); return true; });
	AllowChain::AddFeatureBuildStep("SimProbe", 0, [saw](const CUnit*, const CFeature*, float, Faked) { saw(Veto::FeatureStep); return true; });
	AllowChain::AddWeaponTarget("SimProbe", 0, [saw](unsigned, unsigned, unsigned, unsigned, float*, Faked) { saw(Veto::Target); return true; });
	AllowChain::AddPreDamage("SimProbe", 0, [saw](const PreDamage&, float&, float&, Faked) { saw(Veto::PreDamage); });
}

void SimProbeRule::FrameStart(const SimContext& c) {
	int first = -1;
	const bool traced = c.check && Traced();
	if (traced) Trace::Input("SimProbe", "frame", {});
	c.events.ForEachRaised([&](const Event& e) {
		++seen[static_cast<size_t>(c.phase)];
		if (traced) TraceEvent(e);
		state.Apply(e);
		if (!c.check) return;
		if (first < 0 && e.type == Core::SimHost::EventType::UnitCreated) first = e.id;
		if (stream.size() < MAX_RECORDS) stream.push_back(e);
		else ++dropped;
	});
	if (first >= 0 && !tried) TryWrites(c, first);
}

// The trace's inputs (Host/KT1Trace.h), as Test/Trace reads them back to replay this rule's Core. The first call
// of a recording run writes "init" before anything else.
bool SimProbeRule::Traced() {
	if (!Trace::On("SimProbe")) return false;
	if (traceStarted) return true;
	traceStarted = true;
	Core::Trace::Bytes b;
	b.Put(static_cast<int32_t>(MAX_UNITS));
	b.Put(static_cast<int32_t>(denyCommand));
	Trace::Input("SimProbe", "init", b.View());
	return true;
}

void SimProbeRule::TraceCommand(int unitID, int commandID) {
	Core::Trace::Bytes b;
	b.Put(static_cast<int32_t>(unitID));
	b.Put(static_cast<int32_t>(commandID));
	Trace::Input("SimProbe", "command", b.View());
}

void SimProbeRule::TraceEvent(const Event& e) {
	Core::Trace::Bytes b;
	b.Put(static_cast<uint8_t>(e.type));
	b.Put(e.id);
	b.Put(e.value);
	Trace::Input("SimProbe", "event", b.View());
}

// Check mode only: neither may reach the game (KT1Register.h).
void SimProbeRule::TryWrites(const SimContext& c, int unitID) {
	tried = true;
	c.Order(unitID, ::Command(CMD_SELFD));
	Core::SimHost::DisplayEvent e;
	e.SetText("[SIMPROBE] a check-mode display event arrived");
	c.Emit(e);
}

void SimProbeRule::Count(const SimContext& c) {
	for (size_t t = 0; t < Core::SimHost::EVENT_TYPES; ++t)
		seen[static_cast<size_t>(c.phase)] += c.events.Size(static_cast<Core::SimHost::EventType>(t));
	if (c.phase == Phase::FrameEnd && !c.check && c.frame % reportEvery == 0) Report(c.frame);
}

void SimProbeRule::Report(int frame) {
	char line[Core::SimHost::DISPLAY_TEXT];
	std::snprintf(line, sizeof(line), "[SIMPROBE] f=%d seen=%llu/%llu/%llu cmds=%llu predmg=%llu units=%d",
		frame, (unsigned long long)seen[0], (unsigned long long)seen[1], (unsigned long long)seen[2],
		(unsigned long long)asked[static_cast<size_t>(Veto::Command)],
		(unsigned long long)asked[static_cast<size_t>(Veto::PreDamage)], state.units.index.Size());
	DisplayEvents::Log(line);
}

} // namespace SimProbe

KT1_REGISTER_SYSTEM(SimProbe, 9100, SimProbe::SimProbeRule)

} // namespace KT1
