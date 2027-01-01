/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy: the system around the Core settle step. See EconomySystem.h and KT1Economy.cpp.

#include "EconomySystem.h"
#include "Game/KT1/Core/Economy/EconomySave.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/KT1Trace.h"
#include "Game/KT1/Host/SimContext.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Log/ILog.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1::Economy {

namespace {

namespace CE = Core::Economy;

constexpr float HALF = 0.5f;   // DESIGN: round half up, as the Lua's floor(x + 0.5)

float Param(const UnitDef& def, const char* key, float fallback) {
	const auto it = def.customParams.find(key);
	if (it == def.customParams.end() || it->second.empty()) return fallback;
	char* end = nullptr;
	const float value = std::strtof(it->second.c_str(), &end);
	return end == it->second.c_str() ? fallback : value;
}

CE::DefEconomy Read(const UnitDef& def) {
	CE::DefEconomy d;
	d.production = {Param(def, "eco_production_mass", 0), Param(def, "eco_production_energy", 0)};
	d.infinite = Param(def, "eco_infinite_production", 0) == 1;
	d.productionCap = {std::max(0.0f, Param(def, "eco_production_cap_mass", 0)), std::max(0.0f, Param(def, "eco_production_cap_energy", 0))};
	d.engineMake = {def.resourceMake.metal, def.resourceMake.energy};
	d.upkeep = {Param(def, "eco_upkeep_mass", 0), Param(def, "eco_upkeep_energy", 0)};
	d.radar = std::max(0.0f, Param(def, "eco_radar", 0));
	d.sonar = std::max(0.0f, Param(def, "eco_sonar", 0));
	d.freeSensors = Param(def, "eco_free_sensors", 0) > 0;
	d.restartDelay = Param(def, "eco_restart_delay", -1);
	// REQ CMB-009 R2/R2b, ECO-003 R5: shields and counter fields implement
	// their own recovery. Keep asking for upkeep throughout that recovery.
	if (def.customParams.count("shd_kind") != 0 || Param(def, "spc_jam_blips", 0) > 0
			|| Param(def, "kt1_intel_expand_max", 0) > 0 || Param(def, "kt1_visionpoints_rv_r", 0) > 0   // PARITY:IN8a, IN8b
			|| Param(def, "int_stealth_radar", 0) > 0 || Param(def, "int_stealth_sonar", 0) > 0)
		d.restartDelay = 0;
	const auto code = def.customParams.find("eco_code");
	// 09-012/013: command units and their deputies produce independently of energy-consuming abilities.
	const bool command = Param(def, "command_unit", 0) == 1;
	const bool deputy = code != def.customParams.end() && code->second.starts_with("T3-LAND-DEPUTY-");
	d.natural = Param(def, "eco_natural_producer", (command || deputy) ? 1 : 0) != 0;
	d.converter = code != def.customParams.end() && code->second.find("MFAB") != std::string::npos;
	return d;
}

} // namespace

bool NaturalProducerOnLoad(int32_t id) {
	const CUnit* unit = unitHandler.GetUnit(id);
	return unit != nullptr && unit->unitDef != nullptr && Read(*unit->unitDef).natural;
}

bool System::Checking() const { return Check::InCheck(NAME); }

void System::Start() {
	const auto& all = unitDefHandler->GetUnitDefsVec();
	defs.assign(all.size(), {});
	buildSpeed.assign(all.size(), 0);
	for (const UnitDef& def : all) {
		if (def.id < 0 || static_cast<size_t>(def.id) >= all.size()) continue;
		defs[def.id] = Read(def);
		if (def.builder && def.buildSpeed > 0) buildSpeed[def.id] = def.buildSpeed;
	}
	const int teams = teamHandler.ActiveTeams();
	facts.free.assign(teams, 0);
	facts.overflow.assign(teams, -1);
	facts.overflowDefault = config.overflow_default;
	const float sps = static_cast<float>(Core::Rate::StepsPerSecond());
	CE::StepValues values;
	values.stepsPerSecond = sps;
	// REQ ECO-002 R2 books every step; the settle's own period is the config's (DESIGN)
	values.stepsPerSettle = std::max(1, static_cast<int>(std::floor(sps * config.settle_s + HALF)));
	values.settlesPerSecond = sps / static_cast<float>(values.stepsPerSettle);
	values.powerWindowSeconds = config.power_average_window_s;
	values.fieldRestartSeconds = config.field_restart_delay_s;
	values.stallRestartSeconds = config.stall_restart_delay_s;
	values.spendSeconds = config.spend_average_s;
	values.fieldStep = config.field_step_elmo;
	values.accountingUnit = config.accounting_unit;
	initial = values;
	if (Trace::On(NAME)) taken.Init(MAX_UNITS, teams);
	Reset();
	consumers.assign(1, {});   // LUA_CONSUMER
	handle = 0;
	stepsPerHud = Core::Rate::Every(config.hud_period_s);
	CTimeProfiler::RegisterTimer("KT1::Economy");
}

void System::Reset() {
	const int teams = teamHandler.ActiveTeams();
	step.Init(MAX_UNITS, teams, initial);
	if (!Trace::On(NAME)) return;
	CE::PutInit(bytes, MAX_UNITS, teams, initial);
	Record("init");
}

void System::Done(bool ok) {
	if (Trace::On(NAME)) {
		bytes.Put(static_cast<uint8_t>(ok ? 1 : 0));
		Record("done");
	}
	step.Done(ok);
}

void System::Created(const CUnit& unit) {
	const int def = unit.unitDef->id;
	if (def < 0 || static_cast<size_t>(def) >= buildSpeed.size() || buildSpeed[def] <= 0) return;
	CE::Input in = Change(CE::Op::Builder, unit.id);
	in.rate = buildSpeed[def];
	Do(in);
}

void System::Finished(const CUnit& unit) {
	const int def = unit.unitDef->id;
	if (def < 0 || static_cast<size_t>(def) >= defs.size()) return;
	CE::Input in = Change(CE::Op::Finished, unit.id);
	in.def = defs[def];
	Do(in);
	if (!step.Units().At(unit.id).producer || Checking() || !Check::MayWrite()) return;
	// cancel the engine's own lump income for this unit: an unconditional make adds to the def's, in half-second parts
	CUnit* u = const_cast<CUnit*>(&unit);
	u->resourcesUncondMake.metal = -unit.unitDef->resourceMake.metal * HALF;   // KT1 lint: allow direct-write MayWrite is asked above
	u->resourcesUncondMake.energy = -unit.unitDef->resourceMake.energy * HALF;   // KT1 lint: allow direct-write MayWrite is asked above
}

void System::Destroyed(int unit) { Do(Change(CE::Op::Destroyed, unit)); }

void System::SetValues(float windowSeconds, float fieldRestartSeconds, float stallRestartSeconds) {
	CE::Input in = Change(CE::Op::Values, CE::NO_UNIT);
	in.values = step.Values();
	in.values.powerWindowSeconds = windowSeconds;
	in.values.fieldRestartSeconds = fieldRestartSeconds;
	in.values.stallRestartSeconds = stallRestartSeconds;
	Do(in);
}

void System::Request(int team, CE::Amounts amount, ConsumerId consumer, int unit, uint32_t tag) {
	CE::Input in = Change(CE::Op::Request, unit);
	in.team = team;
	in.amount = amount;
	in.consumer = consumer;
	in.tag = tag;
	Do(in);
}

void System::Gain(int team, CE::Resource resource, float amount) {
	CE::Input in = Change(CE::Op::Gain, CE::NO_UNIT);
	in.team = team;
	in.resource = resource;
	(resource == CE::MASS ? in.amount.m : in.amount.e) = amount;
	Do(in);
}

CE::Input System::Change(CE::Op op, int unit) {
	CE::Input in;
	in.op = op;
	in.unit = unit;
	return in;
}

void System::Do(const CE::Input& in) {
	if (Trace::On(NAME)) {
		CE::Put(bytes, in);
		Record("op");
		CountTraced(in);
	}
	CE::Apply(step, in);
}

void System::CountTraced(const CE::Input& in) {
	const CUnit* unit = in.unit >= 0 ? unitHandler.GetUnit(in.unit) : nullptr;
	tally.Count(in, unit != nullptr ? unit->unitDef->name : "army");
}

// the log is all that comes back from a run on another machine
void System::SayTally() {
	for (int t = 0; t < teamHandler.ActiveTeams(); ++t) {
		const std::string army = "army-" + std::to_string(t);
		tally.Add("stored", army, world.Stored(t));
		tally.Add("storage", army, world.Storage(t));
	}
	tally.Say([](const std::string& kind, const std::string& who, double m, double e, uint64_t rows) {
		LOG("[EcoTally] f=%d %s %s m=%.9g e=%.9g rows=%llu", gs->frameNum, kind.c_str(), who.c_str(), m, e, static_cast<unsigned long long>(rows));
	});
}

void System::Record(const char* column) {
	Trace::Input(NAME, column, bytes.View());
	bytes.Clear();
}

void System::RecordOpen() {
	if (!Trace::On(NAME)) return;
	taken.Take(step, world);
	bytes.Put(static_cast<int32_t>(gs->frameNum));
	taken.Put(bytes);
	Record("settle");
}

void System::RecordClose() {
	if (!Trace::On(NAME)) return;
	taken.Take(step, world);
	bytes.Put(static_cast<int32_t>(gs->frameNum));
	bytes.Put(static_cast<uint8_t>(gs->frameNum % stepsPerHud == 0 ? 1 : 0));
	taken.Put(bytes);
	Record("close");
	constexpr int EVERY = 300;   // frames; a run that is ended loses at most the last ten seconds
	if (gs->frameNum % EVERY < GAME_SPEED / 10) SayTally();
}

ConsumerId System::AddConsumer(void* self, GrantFn grant) {
	consumers.push_back({self, grant});
	return static_cast<ConsumerId>(consumers.size() - 1);
}

// KT1 hot
bool System::Step(CE::Grant& out) {
	ScopedTimer timer(hashString("KT1::Economy"));
	if (!step.Settling()) {
		RecordOpen();
		step.Open(gs->frameNum, world);
	}
	const bool check = Checking();
	static const Core::SimHost::EventBatch NONE;
	const SimContext context{gs->frameNum, Core::SimHost::Phase::FrameStart, {}, NONE, check};
	CE::Grant grant;
	while (step.Next(grant)) {
		// check mode too: the shadow waits while the Lua runs its callback, so a unit it finishes or destroys reaches
		// both settles at the same point
		if (grant.consumer == LUA_CONSUMER) {
			out = grant;
			return true;
		}
		if (grant.consumer < consumers.size()) {
			const Consumer& c = consumers[grant.consumer];
			c.grant(c.self, context, grant.unit, grant.tag, grant.share);
		}
		// A consumer can already have declined a stale grant via Done(false).
		// Record a single decision per grant, including in the replay trace.
		if (step.AwaitingDone()) Done(true);
	}
	Close();
	return false;
}

void System::Close() {
	RecordClose();
	step.Close(gs->frameNum, world);
	if (Checking()) {
		Report();
		return;
	}
	WriteStores();
	WriteFields();
	if (gs->frameNum % stepsPerHud == 0) WriteParams();
}

void System::Save(Core::Registry::Writer& out) const {
	out.U32(handle);
	out.U32(static_cast<uint32_t>(facts.free.size()));
	for (const uint8_t f : facts.free) out.U8(f);
	out.U32(static_cast<uint32_t>(facts.overflow.size()));
	for (const int8_t o : facts.overflow) out.U8(static_cast<uint8_t>(o));
	out.Bool(facts.overflowDefault);
	Core::Economy::SaveAccess::Save(step, out);
}

bool System::Load(Core::Registry::Reader& in) {
	handle = in.U32();
	// per team, sized by Start: another team count is refused
	if (in.U32() != static_cast<uint32_t>(facts.free.size()) || !in.Ok()) return false;
	for (uint8_t& f : facts.free) f = in.U8();
	if (in.U32() != static_cast<uint32_t>(facts.overflow.size()) || !in.Ok()) return false;
	for (int8_t& o : facts.overflow) o = static_cast<int8_t>(in.U8());
	facts.overflowDefault = in.Bool();
	return in.Ok() && Core::Economy::SaveAccess::Load(step, in);
}

} // namespace KT1::Economy
