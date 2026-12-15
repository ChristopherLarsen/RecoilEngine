/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps: the system around the Core walk. See BuildStepsSystem.h and KT1BuildSteps.cpp.

#include "BuildStepsSystem.h"

#include <algorithm>

#include "Game/KT1/Core/BuildSteps/BuildStepsSave.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/KT1Trace.h"
#include "Game/KT1/Host/SimContext.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1::BuildSteps {

namespace {

void Granted(void* self, const SimContext& context, int, uint32_t tag, float share) {
	static_cast<System*>(self)->Grant(tag, share, context.frame);
}

// the config's values until the Lua that still runs hands its own in (Spring.KT1.BuildSteps.Values)
CB::Values Initial(const CB::BuildStepsConfig& c) {
	CB::Values v;
	const int32_t sps = Core::Rate::StepsPerSecond();
	v.stepsPerSecond = sps;
	v.settleSteps = 1;
	v.settlesPerSecond = static_cast<float>(sps);
	v.startHealth = c.construction_start_health;
	v.reclaimFactor = c.reclaim_rate_factor;
	v.captureFactor = c.capture_rate_factor;
	v.repairFactor = c.repair_cost_factor;
	v.unitReclaimFactor = c.unit_reclaim_rate_factor;
	v.unitReclaimMult = c.unit_reclaim_time_mult;
	v.wreckMult = c.wreck_reclaim_time_mult;
	v.workLatency = static_cast<float>(Core::Rate::Steps(c.work_start_latency_s));
	v.reclaimLatency = c.reclaim_start_latency_s >= 0
		? static_cast<float>(Core::Rate::Steps(c.reclaim_start_latency_s)) : v.workLatency;
	v.captureGrace = Core::Rate::Steps(c.capture_grace_s);
	v.exitWait = Core::Rate::Every(c.exit_wait_s);
	v.animSteps = static_cast<float>(Core::Rate::Steps(c.finish_anim_s));
	v.checkS = c.rolloff_check_s;
	v.restartS = c.rolloff_restart_s;
	v.clearAirS = c.rolloff_clear_air_s;
	v.padFree = c.default_pad_free_fraction;
	v.idealStartS = c.rolloff_ideal_start_s;
	v.cell = static_cast<float>(SQUARE_SIZE + SQUARE_SIZE);   // DESIGN: the build grid's two squares, until handed in
	return v;
}

} // namespace

System::System(const CB::BuildStepsConfig& config)
	: config(config)
	, recorder(engine, [](std::span<const uint8_t> row) { Trace::Input(NAME, "log", row); }) {}

bool System::Checking() const { return Check::InCheck(NAME); }

void System::Start() {
	defs = ReadDefs();
	codes.clear();
	for (const UnitDef& def : unitDefHandler->GetUnitDefsVec()) {
		const auto it = def.customParams.find("eco_code");
		if (it == def.customParams.end() || it->second.empty()) continue;
		const std::string code = it->second;
		auto entry = std::find_if(codes.begin(), codes.end(), [&](const auto& c) { return c.first == code; });
		if (entry == codes.end()) entry = codes.insert(codes.end(), {code, {}});
		entry->second.push_back(def.id);
	}
	consumer = 0;
	ready = false;
	CTimeProfiler::RegisterTimer("KT1::BuildSteps");
}

// the consumer is registered here: Economy starts after this system (run order), and a reload keeps the one it has
void System::Reset() {
	if (consumer == Economy::ConsumerId(0)) consumer = Economy::AddConsumer(NAME, this, &Granted);
	engine.SetConsumer(consumer);
	const int teams = teamHandler.ActiveTeams();
	const CB::Values values = Initial(config);
	const CB::CommandIds commands{CMD_CAPTURE};
	if (Trace::On(NAME)) {
		CB::PutInit(bytes, MAX_UNITS, teams, values, defs, commands);
		Send();
	}
	walk.Init(MAX_UNITS, teams, values, defs, commands);
	ready = true;
}

void System::Save(Core::Registry::Writer& out) const {
	out.Bool(ready);
	if (!ready) return;
	out.U32(consumer);
	CB::SaveAccess::Save(walk, out);
}

// a loaded save runs no gadget code, so no Reset came: it registers the consumer, which the economy's saved requests name
bool System::Load(Core::Registry::Reader& in, uint32_t version) {
	if (!in.Bool()) return in.Ok();
	Reset();
	return in.U32() == consumer && in.Ok() && CB::SaveAccess::Load(walk, in, version);
}

void System::Send() {
	Trace::Input(NAME, "log", bytes.View());
	bytes.Clear();
}

CB::World& System::Seen() {
	if (Trace::On(NAME)) return recorder;
	return engine;
}

CB::Input System::Change(CB::Op op, int unit) {
	CB::Input in;
	in.op = op;
	in.unit = unit;
	return in;
}

void System::Do(const CB::Input& in) {
	if (Trace::On(NAME)) {
		CB::PutInput(bytes, in);
		Send();
	}
	walk.Apply(in);
}

// KT1 hot
bool System::Step(CB::Pending& out) {
	ScopedTimer timer(hashString("KT1::BuildSteps"));
	if (Trace::On(NAME)) {
		CB::PutStep(bytes, gs->frameNum);
		Send();
	}
	return walk.Step(gs->frameNum, Seen(), out);
}

void System::Grant(uint32_t tag, float share, int frame) {
	ScopedTimer timer(hashString("KT1::BuildSteps"));
	if (Trace::On(NAME)) {
		CB::PutGrant(bytes, tag, share, frame);
		Send();
	}
	walk.Grant(tag, share, frame, Seen());
}

bool System::AllowCommand(const CB::CommandAsk& ask) {
	if (Trace::On(NAME)) {
		CB::PutCommand(bytes, ask);
		Send();
	}
	return walk.AllowCommand(ask, Seen());
}

bool System::AllowCreation(const CB::CreationAsk& ask) {
	if (Trace::On(NAME)) {
		CB::PutCreation(bytes, ask);
		Send();
	}
	return walk.AllowCreation(ask, Seen());
}

std::span<const int> System::DefsOfCode(const std::string& code) const {
	for (const auto& entry : codes)
		if (entry.first == code) return entry.second;
	return {};
}

int System::DefOfName(const std::string& name) const {
	const UnitDef* def = unitDefHandler->GetUnitDefByName(name);
	return def != nullptr ? def->id : CB::NONE;
}

std::span<const StepEvent> System::Events() {
	events.clear();
	for (const CB::Event& e : walk.Events()) {
		const auto kind = static_cast<StepEventKind>(e.kind);
		events.push_back({kind, e.unit, e.other, e.team, e.finished});
	}
	return events;
}

static_assert(static_cast<int>(StepEventKind::Built) == static_cast<int>(CB::EventKind::Built));
static_assert(static_cast<int>(StepEventKind::Reclaimed) == static_cast<int>(CB::EventKind::Reclaimed));
static_assert(static_cast<int>(StepEventKind::Captured) == static_cast<int>(CB::EventKind::Captured));
static_assert(static_cast<int>(StepEventKind::UnitReclaimed) == static_cast<int>(CB::EventKind::UnitReclaimed));

} // namespace KT1::BuildSteps
