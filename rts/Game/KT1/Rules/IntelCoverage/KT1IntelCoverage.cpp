/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: IntelCoverage (version 1). Which unit each army sees: the sources and their counter fields, the fakes of jammers,
// alliance groups, each army's state of each unit, and the calls of the native passes that decide it (LUA-FREE S07).
//
// Replaces:   the rest of LuaRules/Gadgets/int_coverage.lua (its GameFrame and unit call-ins; the passes were native already)
// Switch:     mod option kt1_intelcoverage = 0 / 1. No check mode: it feeds back into what it reads
// Config:     gamedata/kt1/intelcoverage.lua (the values of gamedata/int_values.lua); per-def data from the unit definitions (CoveragePass.cpp)
// Needs:      Intel, IntelLos, IntelFacts, IntelMemory and Economy on
// Phases:     none: the pass "Intel coverage" drives it, at layer -5 (CoveragePass.cpp)
// State:      Core/IntelCoverage/CoverageState.h
// Saved game: Persist::Saved
// Writes:     the circle index (SupComIntIndex), LOS states of fakes and of records an ally hands over, the radar error vector,
//             the sight radius of a source that goes under water, rules param int_landed
// Lua (synced handles only): CoverageLua.cpp
// Determinism: slots ascending or in the phase lists' order, armies ascending, sets by id; synced random numbers only for a spoof
//             that starts, in slice order, as the Lua.
// Doc:        game-build docs/engine/rules/intel-coverage.md

#include "Game/KT1/Data/Check.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageRule.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

#include "Game/KT1/Audio/Cues/CueApi.h"   // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Intel/IntelReasons.h"
#include "Game/KT1/Core/IntelCoverage/FieldReach.h"
#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Core/UnitAnim/SonarPulse.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Host/RulesLightCheck.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/Host/SimHooks.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"
#include "Game/KT1/Rules/Intel/IntelDetectApi.h"
#include "Game/KT1/Rules/Intel/IntelMemoryApi.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageApi.h"
#include "Game/KT1/Rules/Toggles/TogglesApi.h"
#include "Lua/LuaParser.h"
#include "Lua/SupComIntIndex.h"
#include "Map/Ground.h"
#include "Rendering/Units/SupComGhosts.h"   // KT1 lint: allow sim-draw-include the army's remembered structures, told that one is gone
#include "Sim/Misc/LosHandler.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Log/ILog.h"
#include "System/float3.h"

namespace KT1 {

namespace IC = Core::IntelCoverage;
using IC::NONE;
using IC::V;

namespace {

constexpr const char* NAME = "IntelCoverage";
constexpr float INDEX_OFF = -1.0f;      // DESIGN: State::indexCell, the index is not made
constexpr float MARKERS_EVERY = 0.5f;   // DESIGN: seconds between two looks at the last-known markers

int32_t Every(float seconds, int32_t sps) { return std::max(1, IC::Steps(seconds, sps)); }

} // namespace

IntelCoverage::IntelCoverage() : Rule({NAME, 1, true, "LuaRules/Gadgets/int_coverage.lua", true, false, true, Core::Registry::Persist::Saved}) {}

IntelCoverage* IntelCoverage::Find() {
	static constinit Registry::Kept kept{NAME};
	Rule* r = kept.Get();
	return r != nullptr && r->SwitchMode() == Mode::On ? static_cast<IntelCoverage*>(r) : nullptr;
}

void IntelCoverage::LoadConfig(const LuaTable& cfg) { elmosPerMu = cfg.GetFloat("elmos_per_mu", 8.0f); ReadValues(cfg); }   // DESIGN: 1 map unit = 1 map square = 8 elmos
void IntelCoverage::ConfigValues(Data::Values& v) const { v.Add("elmos_per_mu", elmosPerMu); }

void IntelCoverage::Start() {
	blipWatches.clear();
	explored = {};
	groups.clear();
	sourceLists.Old();
	globalSight.clear();
	const Rule* eco = Registry::Get().Find("Economy");
	if (!IntelDetectApi::Active() || !IntelFactsApi::Active() || IntelMemoryApi::Get() == nullptr || eco == nullptr || eco->SwitchMode() != Mode::On) {
		LOG_L(L_FATAL, "[KT1] kt1_intelcoverage needs kt1_intel, kt1_intellos, kt1_intelfacts, kt1_intelmemory and kt1_economy on");
		std::abort();
	}
	SupComGhosts::SetOwned(true);   // the rule drops the dead ghosts (new game and load alike: the opt-in is not saved)
	stepsPerSecond = Core::Rate::StepsPerSecond();
	sensorFlags.Reset(unitHandler.MaxUnits());
	state.book.Reset(unitHandler.MaxUnits());
	state.indexCell.fill(INDEX_OFF);
	state.fieldCell = INDEX_OFF;
	SetValues(configValues);
	// DS-000035: a dead unit's sight goes when the unit is removed, not when it is killed.
	SimHooks::AddUnitDeleted("IntelCoverage", 0, [this](int id) {
		if (state.sources.erase(id) != 0) Push(id);
	});
	HandDefs();
}

void IntelCoverage::Save(Core::Registry::Writer& w) const {
	IC::Save(state, w);
	explored.Save(w);
}
bool IntelCoverage::Load(Core::Registry::Reader& r, uint32_t version) {
	needInit = true;
	if (version < MinLoadVersion() || version > SaveVersion() || !IC::Load(state, unitHandler.MaxUnits(), r, version < SaveVersion())) return false;
	sensorFlags.Reset(unitHandler.MaxUnits());
	sourceLists.Old();
	explored = {};
	if (version > MinLoadVersion() && !explored.Load(r)) return false;
	groups.clear();
	for (const auto& [fake, jammer] : state.fakeOf) Hide(fake);
	return true;
}

void IntelCoverage::All(std::vector<int32_t>& ids) {
	for (const CUnit* u : unitHandler.GetActiveUnits()) ids.push_back(u->id);   // Spring.GetAllUnits' order
}
bool IntelCoverage::Exists(int32_t unit) { return unitHandler.GetUnit(unit) != nullptr; }
void IntelCoverage::SlotIs(int32_t slot, int32_t unit) {
	if (state.cloaked.size() <= static_cast<size_t>(slot)) state.cloaked.resize(slot + 1, 0);
	state.cloaked[slot] = 0;
	IntelFactsApi::Slot(slot, unit);
}

void IntelCoverage::SetValues(const IC::Values& v) {
	state.values = v;
	needInit = true;
}

void IntelCoverage::SetDefs(std::vector<IC::Def> defs) {
	state.defs = std::move(defs);
	needInit = true;
	std::vector<Core::IntelDetect::Def> d;
	for (const IC::Def& x : state.defs) d.push_back({x.floater, x.fakes > 0, x.canMove, x.hover, true, x.radarStealth, x.sonarStealth, IC::Steps(x.react, stepsPerSecond)});
	IntelDetectApi::Defs(d);
}

void IntelCoverage::UnitCreated(int32_t unit, int32_t def) {
	state.book.Created();
	state.fresh.insert(unit);
	IntelFactsApi::Fresh(unit, true);
	IntelFactsApi::Unsettle(unit);
	const IC::Def& d = state.DefOf(def);
	const bool jammer = d.fakes > 0;
	if (jammer) state.jammers.insert(unit);
	const bool radii = std::any_of(d.r.begin(), d.r.end(), [](float r) { return r > 0; });
	if (!radii && !jammer) return;
	IC::Source s;
	const auto set = [&s](size_t k, float r) {
		s.has[k] = true;
		s.r[k] = r;
		if (k >= IC::FIELD0) { s.field[k - IC::FIELD0].has = true; s.field[k - IC::FIELD0].r = r; }
	};
	for (size_t k = 0; k < IC::KINDS; ++k)
		if (d.r[k] > 0) set(k, d.r[k]);
	if (jammer && state.values.On(V::JamHides)) set(IC::JAM_FIELD, d.jamRadius);
	if (s.has[IC::WATER_VISION] && !s.has[IC::VISION]) set(IC::VISION, 0);   // under water only
	sensorFlags.Forget(unit);
	state.sources[unit] = std::move(s);
	Push(unit);
}

// F.SrcPush: the facts pass is told a unit's source
void IntelCoverage::Push(int32_t unit) {
	const auto it = state.sources.find(unit);
	if (Core::Move::Lighter(Core::Move::RULES_SOURCES)) {
		if (Core::Move::Lighter(Core::Move::RULES_CHECK)) ++RulesLightCheck::counts.changes;
		const bool any = it != state.sources.end();
		if (any || (Core::Move::matchSpeed.rulesFault & 4) == 0)   // PROOF ONLY: 4 a source that is gone stays listed
		sourceLists.Now(unit, any && it->second.has[IC::SONAR], any && it->second.has[IC::CLOAK_FIELD]);
	} else sourceLists.Old();
	if (it == state.sources.end()) { IntelFactsApi::Source(unit, nullptr, nullptr, false, nullptr); return; }
	const IC::Source& s = it->second;
	static constexpr IC::Kind SENSORS[IntelFactsCore::NSENS] = {IC::RADAR, IC::SONAR, IC::OMNI, IC::WATER_VISION};   // the facts pass's order
	float radii[IntelFactsCore::NSENS];
	bool any = false;
	for (int k = 0; k < IntelFactsCore::NSENS; ++k) {
		radii[k] = s.has[SENSORS[k]] ? s.r[SENSORS[k]] : -1.0f;
		any = any || s.has[SENSORS[k]];
	}
	IntelFactsApi::Source(unit, s.has[IC::VISION] ? &s.r[IC::VISION] : nullptr, s.has[IC::WATER_VISION] ? &s.r[IC::WATER_VISION] : nullptr,
		s.NeedsFinish(), any ? &radii : nullptr);
}

void IntelCoverage::FreeFields(IC::Source& s, int32_t unit) {
	for (size_t k = 0; k < IC::FIELDS; ++k) {
		auto& pc = s.field[k].pc;
		if (pc.placed) SupComIntIndex::FreeC(IC::KIND_NAME[k + IC::FIELD0], pc.a, unit);
		pc = {};
	}
}

void IntelCoverage::UnitDestroyed(int32_t unit) {
	state.book.Destroyed(unit);
	state.built.erase(unit);
	state.fresh.erase(unit);
	IntelFactsApi::Fresh(unit, false);
	IntelFactsApi::Unsettle(unit);
	if (const auto it = state.sources.find(unit); it != state.sources.end()) {
		FreeFields(it->second, unit);
		sensorFlags.Forget(unit);
		const CUnit* u = unitHandler.GetUnit(unit);
		if (u != nullptr && IC::HoldsDeathSight(u->beingBuilt, it->second)) it->second = IC::DeathSight(it->second);   // DS-000035
		else state.sources.erase(it);
	}
	state.jammers.erase(unit);
	Push(unit);
	auto* memory = IntelMemoryApi::Get();
	for (const auto& [a, army] : state.armies) memory->Died(a, unit, army.Of(unit) == IC::Seen::Sight);
	state.UnitGone(unit);
	if (!blipWatches.empty()) BlipSourceGone(unit);
	IntelDetectApi::Forget(unit);
}

void IntelCoverage::UnitGiven(int32_t unit) {
	IntelFactsApi::Fresh(unit, true);
	IntelFactsApi::Unsettle(unit);
	state.UnitGiven(unit);
	IntelMemoryApi::Get()->Unwatch(unit);
	IntelDetectApi::Forget(unit);
}

void IntelCoverage::Unsettle(int32_t unit) { IntelFactsApi::Unsettle(unit); }
void IntelCoverage::FakePlaced(int32_t fake, int32_t jammer) { state.fakeOf[fake] = jammer; }
void IntelCoverage::FakesGone(int32_t jammer) {
	state.jamming.erase(jammer);
	for (auto it = state.fakeOf.begin(); it != state.fakeOf.end();) {
		if (it->second != jammer) { ++it; continue; }
		state.jamOffset.erase(it->first);
		it = state.fakeOf.erase(it);
	}
}

// GG.Int.SetRadius (engine cases)
void IntelCoverage::SetRadius(int32_t unit, IC::Kind kind, float r) {
	sensorFlags.Forget(unit);
	IC::Source& s = state.sources[unit];
	s.Resize(kind, r);
	if (kind == IC::VISION || kind == IC::WATER_VISION) {
		if (CUnit* u = unitHandler.GetUnit(unit)) ApplySight(*u, s.LiveSight(elmosPerMu, state.values[V::LandedVision]));
	}
	if (kind >= IC::FIELD0) {
		IC::Field& f = s.field[kind - IC::FIELD0];
		// A disabled field is skipped by Finish. Remove its old circle while we still know its owner.
		if (f.pc.placed) SupComIntIndex::FreeC(IC::KIND_NAME[kind], f.pc.a, unit);
		f = IC::Field{};
		f.has = s.has[kind];
		f.r = s.r[kind];
	}
	IntelFactsApi::Unsettle(unit);
	Push(unit);
}

// the jammers (REQ SPC-006, INT-008 v2 R2): which place their fakes and which lose them this step; RunPass makes the units
const std::vector<IntelCoverage::JamAction>& IntelCoverage::Begin(int32_t f) {
	actions.clear();
	if (f == stepsPerSecond) {   // DESIGN (2026-12-11): a second in, when the map's units are placed
		const std::string on = MatchFacts::Given("civilian_reveal").value_or("");
		if (on == "1" || on == "true") RevealCivilians();
	}
	if (f % Every(MARKERS_EVERY, stepsPerSecond) == 0) {
		std::vector<Core::IntelMemory::Expired> expired;
		IntelMemoryApi::Get()->Expire(f, state.values[V::LastKnownFade] * static_cast<float>(stepsPerSecond), expired);
	}
	state.book.List(f, Every(1.0f, stepsPerSecond), *this);
	const Core::SimHost::EventBatch none;
	const SimContext c{f, Core::SimHost::Phase::FrameStart, Core::SimHost::IdRange::All(), none, false};
	for (const int32_t j : state.jammers) {
		if (state.ResetStep(j, f, stepsPerSecond)) {
			actions.push_back({j, false});
			state.jamming.erase(j);
		}
		const auto gap = state.jamGap.find(j);
		if (gap != state.jamGap.end() && f >= gap->second && state.jamming.count(j) == 0) state.jamGap.erase(gap);
		const CUnit* u = unitHandler.GetUnit(j);
		if (u == nullptr) continue;
		const auto cap = Core::Toggles::Cap::Jamming;
		const bool switches = Toggles::Active(), hasToggle = switches && Toggles::Test(j, cap);
		const bool gated = u->unitDef->customParams.count("spc_jam_enhancement") != 0;   // read live: the kept Def is saved
		// For a multi-switch unit CMD_ONOFF controls activation separately from the jamming switch.
		const bool active = IC::JamSwitchedOn(gated, u->activated, hasToggle, switches && Toggles::Allowed(j, cap), switches && Toggles::Working(j, cap));
		// 12-057: the jammer and its other fields are switched apart. PARITY:IN5 they share the unit's one wait.
		// PARITY:DS-000229 lost energy, carrier storage and the reset gap start the wait too, not only the switch.
		const bool ready = IntelFactsApi::Recharge(j, Core::Intel::Kind::Jammer, !u->beingBuilt, active && !u->kt1Stored && Economy::FieldScale(c, j) > 0 && state.jamGap.count(j) == 0,
			f, IC::Steps(state.DefOf(u->unitDef->id).react, stepsPerSecond));
		// 12-035; intel-stun-check: stun keeps the false contacts, as the original (IntelReasons::StunOff).
		const bool on = ready && !Core::IntelReasons::StunOff(u->IsStunned()) && !Core::IntelReasons::CarriedOff(u->GetTransporter() != nullptr);
		const bool placed = state.jamming.count(j) != 0;
		if (on == placed) continue;
		actions.push_back({j, on});
		if (on) state.jamming.insert(j);
		else state.jamming.erase(j);
	}
	// 12-006: this step's cloak circles, for the units inside them. 12-053: a working sonar's pulse sounds when it is due
	// (the draw side asks the same Due() for the ring).
	sourceLists.Refresh(state.sources);
	if (Core::Move::Lighter(Core::Move::RULES_CHECK)) {
		if (!sourceLists.Same(state.sources) && RulesLightCheck::Say()) LOG_L(L_ERROR, "[KT1Light] MISMATCH source lists");
		if (f % Every(10.0f, stepsPerSecond) == 0) {
			const auto& n = RulesLightCheck::counts;
			LOG("[KT1Light] rules f=%d marks=%lld counted=%lld beside=%lld asks=%lld yes=%s changes=%lld sonars=%d cloaks=%d bad=%lld", f,
				static_cast<long long>(n.marks), static_cast<long long>(n.counted), static_cast<long long>(n.beside), static_cast<long long>(n.asks), RulesLightCheck::YesText().c_str(),
				static_cast<long long>(n.changes), static_cast<int>(sourceLists.Sonar().size()), static_cast<int>(sourceLists.CloakCount()), static_cast<long long>(n.bad));
		}
	}
	hasCloakSource = sourceLists.Cloak();
	const int32_t period = Core::SonarPulse::PeriodSteps(stepsPerSecond);
	for (const int32_t id : sourceLists.Sonar())
		if (Core::SonarPulse::Due(f, id, true, period) && SonarWorks(id)) Cues::Raise("sonar_ping", id);
	return actions;
}

bool IntelCoverage::SonarWorks(int32_t unit) const {
	const auto it = state.sources.find(unit);
	if (it == state.sources.end() || !it->second.has[IC::SONAR]) return false;
	const CUnit* u = unitHandler.GetUnit(unit);
	return u != nullptr && !u->beingBuilt && !Core::IntelReasons::CarriedOff(u->GetTransporter() != nullptr) && !u->kt1Stored && !Core::IntelReasons::StunOff(u->IsStunned())
		&& IntelFactsApi::SonarLive(unit, u->allyteam);
}

bool IntelCoverage::InCloakField(int32_t unit) const {
	if (!hasCloakSource) return false;
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return false;
	const int owner = u->allyteam;
	return SupComIntIndex::SeesAny("cloak_field", &owner, 1, u->pos.x, u->pos.z);
}

const char* IntelCoverageApi::StateName(int allyTeam, int unit) {
	const IntelCoverage* r = IntelCoverage::Find();
	if (r == nullptr) return nullptr;
	const auto it = r->state.armies.find(allyTeam);
	if (it == r->state.armies.end()) return nullptr;
	switch (it->second.Of(unit)) {
		case IC::Seen::Sight: return "seen";
		case IC::Seen::Contact: return "contact";
		case IC::Seen::None: return "none";
		case IC::Seen::Nothing: break;
	}
	return nullptr;
}
bool IntelCoverageApi::Active() { return IntelCoverage::Find() != nullptr; }
bool IntelCoverageApi::ReadRadii(int unit, int owner, IC::RingRadii& out) {
	const IntelCoverage* r = IntelCoverage::Find();
	if (!r || !r->state.started) return false;
	out = {};
	const auto it = r->state.sources.find(unit);
	if (it == r->state.sources.end()) return true;
	const CUnit* u = unitHandler.GetUnit(unit);
	if (!u || u->allyteam != owner || u->beingBuilt || Core::IntelReasons::CarriedOff(u->GetTransporter() != nullptr) || u->kt1Stored || Core::IntelReasons::StunOff(u->IsStunned())) return true;
	// With JamHides off a working jammer still has a fake placement area, but no counter field.
	const float fakeRadius = r->state.jamming.count(unit) ? r->state.DefOf(u->unitDef->id).jamRadius : 0.0f;
	out = it->second.Rings(owner, IntelFactsApi::SourceOf(unit), fakeRadius);
	return true;
}
int IntelCoverageApi::ReconAt(int allyTeam, float x, float z) {
	const IntelCoverage* r = IntelCoverage::Find();
	return r != nullptr ? r->ReconAt(allyTeam, x, z) : 0;
}
IC::WaterSight IntelCoverageApi::WaterSightAt(int allyTeam, float x, float z) {
	const IntelCoverage* r = IntelCoverage::Find();
	return r != nullptr ? r->WaterSightAt(allyTeam, x, z) : IC::WaterSight::NoRule;
}
IC::Sight IntelCoverageApi::VisionAt(int allyTeam, float x, float z) {
	const IntelCoverage* r = IntelCoverage::Find();
	return r != nullptr ? r->VisionAt(allyTeam, x, z) : IC::Sight::NoRule;
}
IC::Sight IntelCoverageApi::RadarAt(int allyTeam, float x, float z) {
	const IntelCoverage* r = IntelCoverage::Find();
	return r != nullptr ? r->RadarAt(allyTeam, x, z) : IC::Sight::NoRule;
}
bool IntelCoverageApi::OrdinarySeen(int allyTeam, float x, float y, float z) {
	return losHandler->GetGlobalLOS(allyTeam)
		|| IC::SeenOr(VisionAt(allyTeam, x, z), [&] { return losHandler->InLos(float3(x, y, z), allyTeam); });
}
bool IntelCoverageApi::PointSeen(int allyTeam, float x, float y, float z, bool synced) {
	if (losHandler->GetGlobalLOS(allyTeam)) return true;
	return IC::PointSeen(y, CGround::GetWaterLevel(x, z, synced),
		[&] { return OrdinarySeen(allyTeam, x, y, z); },
		[&] { return WaterSightAt(allyTeam, x, z); });
}
bool IntelCoverageApi::Cloaked(int unit, bool fallback) {
	const IntelCoverage* r = IntelCoverage::Find();
	if (r == nullptr || !r->state.started) return fallback;
	const int slot = r->state.book.SlotOf(unit);
	return slot > 0 && static_cast<size_t>(slot) < r->state.cloaked.size() && r->state.cloaked[slot] != 0;
}
bool IntelCoverageApi::SonarWorks(int unit) {
	const IntelCoverage* r = IntelCoverage::Find();
	return r != nullptr && r->SonarWorks(unit);
}
void IntelCoverageApi::Sonars(std::vector<int32_t>& out) {
	const IntelCoverage* r = IntelCoverage::Find();
	out.clear();
	if (r != nullptr) r->Sonars(out);
}
bool IntelCoverageApi::InCloakField(int unit) {
	const IntelCoverage* r = IntelCoverage::Find();
	return r != nullptr && r->InCloakField(unit);
}
const CUnit* IntelCoverageApi::BodyOf(const CUnit* unit) {
	if (unit == nullptr || !Fakes::Is(unit)) return unit;
	const IntelCoverage* r = IntelCoverage::Find();
	if (r == nullptr) return unit;
	const auto it = r->state.fakeOf.find(unit->id);
	const CUnit* jammer = it != r->state.fakeOf.end() ? unitHandler.GetUnit(it->second) : nullptr;
	return jammer != nullptr ? jammer : unit;
}
bool IntelCoverageApi::HoldsFalse(int allyTeam, const CUnit* target, bool mobile) {
	if (target == nullptr || !Fakes::Is(target)) return false;
	const IntelCoverage* r = IntelCoverage::Find();
	return r != nullptr && Core::Targeting::HoldsFalse(r->FalseContactOf(allyTeam, target->id), mobile);
}
bool IntelCoverageApi::OrderHolds(const CUnit* target) {
	if (target == nullptr || !Fakes::Is(target)) return true;
	const IntelCoverage* r = IntelCoverage::Find();
	return r != nullptr && r->OrderHoldsOn(target->id);
}
bool IntelCoverageApi::HasArmy(int allyTeam) {
	const IntelCoverage* r = IntelCoverage::Find();
	return r != nullptr && r->state.armies.count(allyTeam) != 0;
}

// ORDER: 4005, after IntelFacts (4000) and IntelLos (4001)
KT1_REGISTER_SYSTEM(IntelCoverage, 4005, IntelCoverage)

} // namespace KT1
