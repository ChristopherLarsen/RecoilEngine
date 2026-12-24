/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule IntelCoverage: the pass (int_coverage.lua GameFrame after the jammers). KT1IntelCoverage.cpp says what the rule is.

#pragma GCC optimize("fp-contract=off")

#include <set>
#include <algorithm>
#include <cmath>
#include <string>
#include <variant>
#include "Game/KT1/Core/Move/SpeedChoices.h" // KT1 hook: match-wide path choices
#include "Game/KT1/Host/Patrol.h"

#include "ExternalAI/SkirmishAIHandler.h"
#include "Game/KT1/Core/Economy/Upkeep.h"
#include "Game/KT1/Core/Intel/IntelReasons.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/Host/StepCosts.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"
#include "Game/KT1/Rules/Intel/IntelDetectApi.h"
#include "Game/KT1/Rules/Intel/IntelMemoryApi.h"
#include "Game/KT1/Rules/Intel/Visibility.h"
#include "Game/KT1/Rules/Intel/KT1IntelFactsLua.h"
#include "Game/KT1/Rules/Toggles/TogglesApi.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageRule.h"
#include "Lua/LuaRulesParams.h"
#include "Lua/SupComIntIndex.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Rendering/Units/SupComGhosts.h"   // KT1 lint: allow sim-draw-include seed remembered civilian structures
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Log/ILog.h"
#include "System/SpringMath.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace IC = Core::IntelCoverage;
namespace FC = IntelFactsCore;
using IC::NONE;
using IC::V;

namespace {

constexpr float VISION_BUCKET = 128.0f, SENSOR_BUCKET = 1024.0f;   // DESIGN: elmos of one bucket of the circle index
constexpr float FINE_BLOCK = 16.0f, COARSE_BLOCK = 4.0f;           // DESIGN: cells per version block side, fine and coarse
constexpr float ERROR_SIZE = 64.0f;                                // DESIGN: the armies' radar error size (int_coverage ERR)
constexpr int32_t NEVER = 1000000000;                              // DESIGN: the engine never moves the error itself
constexpr float HALF = 0.5f, TWO = 2.0f;                           // DESIGN: a cell's centre; a full turn is 2 pi
constexpr int32_t ALSO = 4, NOW_MASK = 3;                          // DESIGN: Intel's event codes, now + 4 * also
constexpr size_t EVENT = 3;                                        // DESIGN: unit, army, code

const V CELL_OF[IC::FIELD0] = {V::CellVision, V::CellWaterVision, V::CellRadar, V::CellSonar, V::CellOmni};

const Core::SimHost::EventBatch& NoEvents() {
	static const Core::SimHost::EventBatch* none = new Core::SimHost::EventBatch;   // never freed: no destructor at exit
	return *none;
}
SimContext Context(int32_t f) { return {f, Core::SimHost::Phase::FrameStart, Core::SimHost::IdRange::All(), NoEvents(), false}; }

bool Allied(int a, int b) {   // an ally team's relation is read through its first team, both ways
	const auto first = [](int ally) {
		for (int t = 0; t < teamHandler.ActiveTeams(); ++t)
			if (teamHandler.Team(t) != nullptr && teamHandler.AllyTeam(t) == ally) return t;
		return static_cast<int>(NONE);
	};
	const int ta = first(a), tb = first(b);
	return ta != NONE && tb != NONE && teamHandler.AlliedTeams(tb, ta) && teamHandler.AlliedTeams(ta, tb);
}

bool Suppressed(const CUnit* unit, int observer) {
	if (unit == nullptr) return false;
	const int modes = Visibility::Read(unit->modParams);
	if (modes < 0) return false;
	const int owner = unit->allyteam;
	const bool neutral = owner == teamHandler.GaiaAllyTeamID() || unit->IsNeutral();
	const auto relation = Core::Visibility::For(owner == observer, neutral, Allied(observer, owner));
	return Core::Visibility::Get(static_cast<uint8_t>(modes), relation) == Core::Visibility::Mode::Never;
}

float MapX() { return static_cast<float>(mapDims.mapx * SQUARE_SIZE); }
float MapZ() { return static_cast<float>(mapDims.mapy * SQUARE_SIZE); }

} // namespace

bool IntelCoverage::Sees(const char* kind, int32_t army, float x, float z) const {
	const Group& g = groups[army];
	return SupComIntIndex::SeesAny(kind, g.data(), static_cast<int>(g.size()), x, z);
}

bool IntelCoverage::InGroup(int32_t army, int32_t ally) const {
	const Group& g = groups[army];
	return std::find(g.begin(), g.end(), ally) != g.end();
}

int IntelCoverage::ReconAt(int army, float x, float z) const {
	if (army < 0 || static_cast<size_t>(army) >= groups.size() || army == gaia
		|| !IC::OnMap(x, z, MapX(), MapZ())) return 0;
	// Recheck current relations as a viewer can change focus between recon ticks.
	bool known = false;
	for (const int a : groups[army]) {
		if (a != army && !Allied(army, a)) continue;
		if (SupComIntIndex::SeesAny("vision", &a, 1, x, z)) return 2;
		known |= explored.ExploredAt(a, x, z);
	}
	return IC::ExploredMap::Show(false, known);
}

IC::WaterSight IntelCoverage::WaterSightAt(int army, float x, float z) const {
	if (!state.started || army < 0 || static_cast<size_t>(army) >= groups.size() || groups[army].empty()) return IC::WaterSight::NoRule;
	return IC::GridSight(x, z, MapX(), MapZ(), [&] { return Sees(IC::KIND_NAME[IC::WATER_VISION], army, x, z); });
}

IC::Sight IntelCoverage::VisionAt(int army, float x, float z) const {
	if (!state.started || army < 0 || static_cast<size_t>(army) >= groups.size() || groups[army].empty()) return IC::Sight::NoRule;
	return IC::GridSight(x, z, MapX(), MapZ(), [&] { return Sees(IC::KIND_NAME[IC::VISION], army, x, z); });
}

// rr-088: circles that hills do not block. PARITY:faf-re sim/CIntelGrid.cpp (radar and omni are the same kind of grid as vision)
IC::Sight IntelCoverage::RadarAt(int army, float x, float z) const {
	if (!state.started || army < 0 || static_cast<size_t>(army) >= groups.size() || groups[army].empty()) return IC::Sight::NoRule;
	return IC::GridSight(x, z, MapX(), MapZ(), [&] {
		return Sees(IC::KIND_NAME[IC::RADAR], army, x, z) || Sees(IC::KIND_NAME[IC::OMNI], army, x, z);
	});
}

// F.CppSync: the circle indexes are made anew when a cell size changes
void IntelCoverage::SyncIndex(bool& made) {
	const auto one = [&made](const char* kind, float bucket, float have, float want) {
		if (have == want) return;
		SupComIntIndex::ClearC(kind);
		if (want >= 0) SupComIntIndex::InitC(kind, bucket, want);
		made = true;
	};
	const auto& v = state.values;
	const float mu = v.On(V::CellRule) ? elmosPerMu : 0.0f;   // 0: no cell rule
	const bool off = mu > 0 && v[V::HeightK] != 0;
	for (size_t k = 0; k < IC::FIELD0; ++k) {
		const float want = off ? -1.0f : v[CELL_OF[k]] * mu;
		one(IC::KIND_NAME[k], k == IC::VISION ? VISION_BUCKET : SENSOR_BUCKET, state.indexCell[k], want);
		state.indexCell[k] = want;
	}
	const float want = off ? -1.0f : v[V::CellField] * mu;
	for (size_t k = IC::FIELD0; k < IC::KINDS; ++k) one(IC::KIND_NAME[k], SENSOR_BUCKET, state.fieldCell, want);
	state.fieldCell = want;
}

// 12-015 / 12-057 / 12-066 / 12-067: the per-def facts data the Lua init (LInit) used to pass; native init left it empty
namespace {
float DefNum(const UnitDef& def, const char* key) {   // 0: none
	const auto it = def.customParams.find(key);
	return it != def.customParams.end() ? std::strtof(it->second.c_str(), nullptr) : 0.0f;
}
}
void IntelCoverage::FactsDefData(FC::Cfg& c, size_t n) const {
	c.reactDef.assign(n, -1);                                                 // DESIGN: -1 = the global reactTicks
	c.grow.assign(n, 0); c.defOff.assign(n, 0); c.shoreSonar.assign(n, 0); c.freeOmni.assign(n, 0);
	bool growSet = false;
	for (size_t d = 0; d < n; ++d) {
		const UnitDef* def = unitDefHandler->GetUnitDefByID(static_cast<int>(d));
		if (def == nullptr) continue;
		c.reactDef[d] = IC::Steps(state.DefOf(static_cast<int32_t>(d)).react, stepsPerSecond);   // PARITY:12-057
		c.defOff[d] = DefNum(*def, "kt1_intel_default_off_human") > 0.0f;     // PARITY:12-067
		c.shoreSonar[d] = DefNum(*def, "kt1_intel_sonar_off_ashore") > 0.0f;   // PARITY:IN3
		c.freeOmni[d] = DefNum(*def, "kt1_intel_free_omni") > 0.0f;           // PARITY:fa-lua ActiveIntel.Omni, FreeIntel
		const float mx = DefNum(*def, "kt1_intel_expand_max");                // PARITY:12-066 radii in MU
		if (mx <= 0.0f) continue;
		c.grow[d] = 1;
		if (growSet) continue;                                                // PLACEHOLDER 12-066: one step and floor for all growers (one in data)
		growSet = true;
		// shares of the unit's own sight radius, so a radius that is the smallest circle grows and one that is the largest shrinks
		const float own = state.DefOf(static_cast<int32_t>(d)).r[IC::VISION];
		const float full = own > 0 ? own : mx;
		const float pass = static_cast<float>(c.rules.steps.FG) / static_cast<float>(stepsPerSecond);
		const float every = DefNum(*def, "kt1_intel_expand_interval");       // seconds a step; none: one step a pass
		c.growStep = DefNum(*def, "kt1_intel_expand_step") * (every > 0 ? pass / every : 1.0f) / full;
		c.growMin = DefNum(*def, "kt1_intel_expand_min") / full;
		c.growMax = mx / full;
	}
	// 12-067: allies share sight but can have different controllers and initial toggle states.
	c.humanTeam.assign(teamHandler.ActiveTeams(), 0);
	for (int t = 0; t < teamHandler.ActiveTeams(); ++t)
		c.humanTeam[t] = !teamHandler.Team(t)->gaia && !skirmishAIHandler.HasSkirmishAIsInTeam(t);
}

// F.EngInit
void IntelCoverage::InitFacts() {
	if (!needInit) return;
	needInit = false;
	const auto& v = state.values;
	FC::Cfg c;
	FC::Geometry& g = c.rules.geo;
	g.fe = v[V::FineCell] * elmosPerMu; g.ce = v[V::CoarseCell] * elmosPerMu;
	g.fnx = std::ceil(MapX() / g.fe); g.fnz = std::ceil(MapZ() / g.fe);
	g.cnx = std::ceil(MapX() / g.ce); g.cnz = std::ceil(MapZ() / g.ce);
	g.FB = FINE_BLOCK; g.CB = COARSE_BLOCK; g.VS = VISION_BUCKET; g.SS = SENSOR_BUCKET;
	g.MU = elmosPerMu;
	c.rules.cell = v[V::CellVision] * elmosPerMu;
	c.rules.redrawFraction = state.plan.redrawFraction;
	c.rules.restampOnCell = v.On(V::RestampOnCell);
	c.rules.landedHeight = v[V::LandedHeight]; c.rules.landedVision = v[V::LandedVision];
	FC::Seconds sec;
	sec.redrawInterval = v[V::RedrawInterval];
	sec.moveLagEnter = state.plan.lagEnter; sec.moveLagLeave = state.plan.lagLeave;
	sec.redrawPeriod = v[V::RedrawPeriod]; sec.refTick = v[V::RefTick]; sec.factsGridTicks = v[V::FactsGridTicks];
	c.rules.steps = FC::Steps::From(sec, stepsPerSecond, true, state.plan.SG);
	c.unfinished = v.On(V::Unfinished); c.waterSeesSub = v.On(V::WaterSeesSub);
	c.sensors = 1;
	const V sens[FC::NSENS] = {V::CellRadar, V::CellSonar, V::CellOmni, V::CellWaterVision};
	for (int k = 0; k < FC::NSENS; ++k) c.sensCell[k] = v[sens[k]] * elmosPerMu;
	const size_t n = unitDefHandler->NumUnitDefs() + 1;
	const UnitDef* blip = unitDefHandler->GetUnitDefByName("spc_blip");
	for (size_t d = 0; d < n; ++d) {
		const IC::Def& x = state.DefOf(static_cast<int32_t>(d));
		const bool finish = x.mayCloak || x.fakes > 0;
		c.air.push_back(x.air); c.cloak.push_back(x.mayCloak); c.onoff.push_back(x.onoff); c.lua.push_back(finish);
		c.full.push_back(finish || (blip != nullptr && static_cast<size_t>(blip->id) == d));
	}
	FactsDefData(c, n);
	IntelFactsApi::Init(c);
}

void IntelCoverage::FirstPass() {
	for (const auto& [u, s] : state.sources) Push(u);
	// the facts pass keeps the leaving points of vision and radar
	SupComIntIndex::ClearC("vision_leave");
	SupComIntIndex::InitC("vision_leave", VISION_BUCKET, state.values[V::CellVision] * elmosPerMu);
	SupComIntIndex::ClearC("radar_leave");
	SupComIntIndex::InitC("radar_leave", SENSOR_BUCKET, state.values[V::CellRadar] * elmosPerMu);
	state.started = true;
}

void IntelCoverage::FreeAllFields(int32_t keepStamp) {
	for (auto& [u, s] : state.sources)
		for (size_t k = 0; k < IC::FIELDS; ++k) {
			auto& pc = s.field[k].pc;
			if (!pc.placed || (keepStamp >= 0 && pc.mark == keepStamp)) continue;
			SupComIntIndex::FreeC(IC::KIND_NAME[k + IC::FIELD0], pc.a, u);
			pc = {};
		}
}

const std::vector<IntelCoverage::Note>& IntelCoverage::Run(int32_t f, bool changed) {
	notes.clear();
	const auto& v = state.values;
	if (changed) state.book.Stable(*this);
	const IC::Plan plan = IC::Plan::From(v, stepsPerSecond);
	bool all0 = !state.planned || !state.plan.SameRules(plan) || state.exact != v.On(V::ExactVision)
		|| state.reqRaster != v.On(V::ReqRaster) || state.cellRule != v.On(V::CellRule);
	state.plan = plan;
	state.planned = true;
	state.exact = v.On(V::ExactVision); state.reqRaster = v.On(V::ReqRaster); state.cellRule = v.On(V::CellRule);
	bool made = false;
	SyncIndex(made);
	if (!plan.production) {
		if (!refusedSaid) LOG("[INT] frame %d: not the production intel rule: the intel pass is skipped", f);
		refusedSaid = true;
		return notes;
	}
	gaia = teamHandler.GaiaAllyTeamID();
	armyCount = teamHandler.ActiveAllyTeams();
	InitFacts();
	if (!explored.Ready()) {
		explored.Reset(MapX(), MapZ(), v[V::CellVision] * elmosPerMu);
		all0 = true; // seed present sight on legacy saves, without inventing earlier exploration
	}
	if (!state.started) { FirstPass(); all0 = true; }
	if (made) { IntelFactsApi::Reset(); FreeAllFields(NONE); }
	++state.stamp;
	state.book.SetPhases(plan.SG);
	{ const StepCosts::Slice t(StepCosts::ICFacts); SCOPED_TIMER("KT1::IntelCoverage::Facts"); Facts(f, all0); }
	if (all0) FreeAllFields(state.stamp);   // circles not written this pass
	const int32_t turn = plan.RT > 0 ? TurnArmy(f) : NONE;
	// Retire old contacts immediately on alliance or global sight changes,
	// even if they happen just after the affected army's normal turn.
	bool refreshSight;
	{ const StepCosts::Slice t(StepCosts::ICLists); SCOPED_TIMER("KT1::IntelCoverage::Lists"); Lists(f, turn); refreshSight = Groups(); }
	const bool initialized = globalSight.size() == static_cast<size_t>(armyCount);
	globalSight.resize(armyCount);
	for (int a = 0; a < armyCount; ++a) {
		const bool on = losHandler->GetGlobalLOS(a);
		if (initialized && on != globalSight[a]) refreshSight = true;
		globalSight[a] = on;
	}
	if (refreshSight) {
		freshList.clear();
		for (int j = 1; j <= state.book.Count(); ++j)
			if (state.book.UnitAt(j) != NONE) freshList.push_back(j);
	}
	{ const StepCosts::Slice t(StepCosts::ICDetect); SCOPED_TIMER("KT1::IntelCoverage::Detect"); Detect(f, turn, refreshSight); }
	for (int a = 0; a < armyCount; ++a) {
		if (a == gaia) continue;
		state.ArmyOf(a);
		{
			const StepCosts::Slice t(StepCosts::ICFake);
			if (refreshSight) FakeContacts(f, a, freshList);
			else if (plan.RT > 0) FakeContacts(f, a, a == turn ? turnList : freshList);
			else FakeContacts(f, a, slice);
		}
		const StepCosts::Slice t(StepCosts::ICMemory);
		SCOPED_TIMER("KT1::IntelCoverage::Memory");
		Memory(f, a);
	}
	const StepCosts::Slice snapSlice(StepCosts::ICSnap);
	SCOPED_TIMER("KT1::IntelCoverage::Snap");
	for (const int32_t slot : slice) SpoofAndSnap(slot);
	state.fresh.clear();
	return notes;
}

bool IntelCoverage::Grows(int32_t def) const {
	const FC::Cfg* c = IntelFactsApi::Config();
	return c != nullptr && def >= 0 && static_cast<size_t>(def) < c->grow.size() && c->grow[def] != 0;
}

// PARITY:IN8a (lua.nx2 EnergyManagerBrainComponent.lua:292-300, defaultcomponents.lua:63-68): a viewer's own omni goes with an empty
// store also while it is idle and asks for no upkeep, so the economy's answer alone does not cover it
bool IntelCoverage::ViewerStarved(const SimContext& c, const CUnit& u) const {
	return Economy::StoreDepleted(c, u.team) && DefNum(*u.unitDef, "kt1_visionpoints_rv_upkeep") > 0;
}

// the facts pass over this step's slice, then what this rule finishes: cloak, jammers, the counter fields
void IntelCoverage::Facts(int32_t f, bool all0) {
	const SimContext c = Context(f);
	auto& book = state.book;
	int32_t n = book.Count();
	if (!all0) {
		book.Candidates(f, state.plan.SG, state.plan.FG, state.fresh, cand);
		n = static_cast<int32_t>(cand.size());
	}
	book.ClearNew();
	for (int32_t i = 0; i < n; ++i) {
		const int32_t u = book.UnitAt(all0 ? i + 1 : cand[i]);
		if (u == NONE) continue;
		const auto lookup = [&] {
			const auto it = state.sources.find(u);
			if (it == state.sources.end()) return false;
			const auto& has = it->second.has;
			return has[IC::RADAR] || has[IC::SONAR] || has[IC::OMNI] || has[IC::WATER_VISION];
		};
		const CUnit* unit = unitHandler.GetUnit(u);
		if (unit != nullptr && Grows(unit->unitDef->id)) {
			// PARITY:IN8b anything but its whole upkeep counts as a shortage for a growing sight
			float share = 0;
			const bool fed = Economy::UpkeepShare(c, u, share) ? share >= 1.0f : !Economy::Active();
			IntelFactsApi::Answers(u, !fed, Economy::FieldScale(c, u));
			continue;
		}
		if (KT1::Patrol::Sensors() ? sensorFlags.NeedsAnswers(u, lookup) : lookup())
			IntelFactsApi::Answers(u, Economy::EnergyIntelOff(c, u) || (unit != nullptr && ViewerStarved(c, *unit)), Core::Economy::FreeSensorScale(Economy::FreeSensors(c, u), Economy::FieldScale(c, u)));   // DS-000251
	}
	IntelFactsApi::Run(cand, !all0, n, f, state.stamp, all0, out);
	const bool skipKnown = (Core::Move::matchSpeed.pathProbe & 4) != 0;
	for (const auto& s : out.vision) if (s.army != gaia) explored.Mark(s.army, s.x, s.z, s.radius, skipKnown);
	for (const auto& d : out.drop) book.Drop(d.a, d.b, *this);
	for (const auto& e : out.events) FactEvent(e);
	for (const auto& r : out.radii)
		if (CUnit* u = unitHandler.GetUnit(r.unit)) ApplySight(*u, r.elmos);
	for (const auto& p : out.fin) Finish(f, p.a, p.b);
}

void IntelCoverage::ApplySight(CUnit& u, float elmos) {
	auto& p = u.modParams["int_vision_live"];
	p.los = LuaRulesParams::RULESPARAMLOS_PRIVATE | LuaRulesParams::RULESPARAMLOS_ALLIED;
	p.value.emplace<float>(elmos);
	const int radius = static_cast<int>(std::clamp(elmos, 0.0f, static_cast<float>(MAX_UNIT_SENSOR_RADIUS)));
	if (radius == u.realLosRadius) return;
	u.realLosRadius = radius;
	u.ChangeLos(radius, u.realAirLosRadius);
}

void IntelCoverage::FactEvent(const IntelFactsApi::Event& e) {
	CUnit* u = unitHandler.GetUnit(e.unit);
	const auto it = state.sources.find(e.unit);
	if (u == nullptr) return;
	if (e.landed) {
		if (it != state.sources.end()) {
			IC::Source& s = it->second;
			s.landed = e.on ? 1 : 0;
			// MOV-015 v5: the engine's own sight follows the landed share of whichever radius is live (vision, or water vision under water), restored whole on takeoff
			if (s.has[IC::VISION]) ApplySight(*u, s.LiveSight(elmosPerMu, state.values[V::LandedVision]));
		}
		LuaRulesParams::Param& p = u->modParams["int_landed"];   // as Spring.SetUnitRulesParam writes it, { allied = true }
		p.los = LuaRulesParams::RULESPARAMLOS_PRIVATE | LuaRulesParams::RULESPARAMLOS_ALLIED;
		p.value.emplace<float>(e.on ? 1.0f : 0.0f);
		return;
	}
	if (it == state.sources.end() || !it->second.has[IC::VISION]) return;
	IC::Source& s = it->second;
	s.under = e.on ? 1 : 0;
	ApplySight(*u, s.LiveSight(elmosPerMu, state.values[V::LandedVision]));
}

bool IntelCoverage::IsCloaked(const CUnit& u, const IC::Def& d) const {
	if (u.isCloaked) return true;
	const auto it = u.modParams.find("int_cloak");
	if (it != u.modParams.end() && std::holds_alternative<float>(it->second.value) && std::get<float>(it->second.value) == 1.0f) return true;
	const bool cloak = Toggles::Active() && Toggles::Test(u.id, Core::Toggles::Cap::Cloak) ?
		Toggles::Allowed(u.id, Core::Toggles::Cap::Cloak) && Toggles::Working(u.id, Core::Toggles::Cap::Cloak) : u.activated;
	// 11-115: cloak an installed upgrade granted (the def has none of its own); the def needs mayCloak (int_cloak_param)
	const bool grant = Toggles::Active() && !Toggles::Test(u.id, Core::Toggles::Cap::Cloak)
		&& Toggles::Allowed(u.id, Core::Toggles::Cap::Cloak) && Toggles::Working(u.id, Core::Toggles::Cap::Cloak);
	return ((d.cloak && cloak) || grant) && !Economy::EnergyIntelOff(Context(gs->GetLuaSimFrame()), u.id);
}

// F.SrcLua and the loop around it
void IntelCoverage::Finish(int32_t f, int32_t slot, int32_t flags) {
	const int32_t unit = state.book.UnitAt(slot);
	const CUnit* u = unit != NONE ? unitHandler.GetUnit(unit) : nullptr;
	const FC::Row* row = IntelFactsApi::RowOf(slot);
	if (u == nullptr || row == nullptr) return;
	const IC::Def& d = state.DefOf(row->def);
	const bool built = (flags & IntelFactsLua::FL_BUILDING) == 0;
	const bool available = built && (flags & IntelFactsLua::FL_STORED) == 0
		&& !Core::IntelReasons::CarriedOff((flags & IntelFactsLua::FL_CARRIED) != 0)
		&& !Core::IntelReasons::StunOff((flags & IntelFactsLua::FL_STUNNED) != 0);
	const bool cloak = d.mayCloak && IsCloaked(*u, d);
	const int32_t hold = IC::Steps(d.react, stepsPerSecond);
	// 12-057: the personal cloak uses its actual switch, including a human player's initial off state.
	// PARITY:DS-000229 a cloak that an upgrade or standing still grants waits as well; IsCloaked already asks for energy.
	const bool stored = (flags & IntelFactsLua::FL_STORED) != 0;
	const bool cloakReady = d.mayCloak && IntelFactsApi::Recharge(unit, Core::Intel::Kind::Cloak, built, cloak && !stored, f, hold);
	state.cloaked[slot] = cloakReady && available ? 1 : 0;
	if (d.fakes > 0) state.jamSlot[unit] = slot;   // REQ SPC-006 v3 R2: its fakes ask its cover
	const auto it = state.sources.find(unit);
	if (it == state.sources.end()) return;
	IC::Source& s = it->second;
	const SimContext c = Context(f);
	if (built) state.built.insert(unit); else state.built.erase(unit);
	if (!s.NeedsFinish()) return;
	bool active = !d.onoff || (flags & IntelFactsLua::FL_ACTIVE) != 0;
	if (Toggles::Active()) {
		// Single-cap CMD_ONOFF changes the script bit only. The T3 cloak mast controls both fields together.
		using Core::Toggles::Cap;
		const Cap cap = Toggles::Test(unit, Cap::Stealth) ? Cap::Stealth : Cap::Cloak;
		if (Toggles::Test(unit, cap)) active = active && Toggles::Allowed(unit, cap) && Toggles::Working(unit, cap);
	}
	// PARITY:DS-000229 fields wait after lost energy and carrier storage too. One wait covers a unit's fields: its energy is one.
	// A unit with no field but its jammer's has no such kind: it must not stop the jammer's wait.
	bool scaled = false, fields = false;
	for (size_t k = 0; k < IC::FIELDS; ++k) {
		scaled |= s.field[k].has && IC::FieldScales(k);
		fields |= s.field[k].has && !(k + IC::FIELD0 == IC::JAM_FIELD && d.fakes > 0);
	}
	const bool powered = scaled ? Economy::FieldScale(c, unit) > 0 : !Economy::EnergyIntelOff(c, unit);
	const bool ready = fields && IntelFactsApi::Recharge(unit, Core::Intel::Kind::Fields, built, active && powered && !stored, f, hold);
	for (size_t k = 0; k < IC::FIELDS; ++k) {
		IC::Field& field = s.field[k];
		if (!field.has) continue;
		float r = field.r;
		if (IC::FieldScales(k)) r = r * Economy::FieldScale(c, unit);
		else if (Economy::EnergyIntelOff(c, unit)) r = 0;   // cloak does not use averaged power
		const bool on = k + IC::FIELD0 == IC::JAM_FIELD && d.fakes > 0 ? state.jamming.count(unit) != 0 : ready;
		field.live = available && on && r > 0;
		field.dr = field.live ? r : 0;
		DrawField(f, unit, k, field, row->own, row->px, row->pz);
	}
}

void IntelCoverage::DrawField(int32_t f, int32_t unit, size_t k, IC::Field& field, int32_t army, float x, float z) {
	const char* kind = IC::KIND_NAME[k + IC::FIELD0];
	if (field.drawnFor != NONE && (field.drawnFor != army || !field.live)) {
		if (field.pc.placed) SupComIntIndex::FreeC(kind, field.pc.a, unit);
		field.pc = {};
		field.drawnFor = NONE;
	}
	const FC::Cfg* cfg = IntelFactsApi::Config();
	if (!field.live || cfg == nullptr) return;
	const FC::Rules& rules = cfg->rules;
	const float cell = state.fieldCell, fr = static_cast<float>(f);
	float qx, qz, sx, sz;
	FC::Stamp(rules, field.st, x, z, field.dr * elmosPerMu, fr, cell, qx, qz);
	FC::Shot(rules.steps, field.sh, qx, qz, cell, fr, sx, sz);
	const float ce = FC::Reach(field.dr, elmosPerMu, cell), r2 = FC::CircleR2(ce, cell);
	auto& pc = field.pc;
	const bool same = pc.placed && pc.a == army && pc.x == sx && pc.z == sz && pc.r2 == r2 && pc.ce == ce;
	if (!same) SupComIntIndex::PutC(kind, army, unit, sx, sz, r2, state.stamp, ce);
	pc.a = army; pc.mark = state.stamp; pc.x = sx; pc.z = sz; pc.r2 = r2; pc.ce = ce; pc.placed = true;
	field.drawnFor = army;
}

// F.TurnAlly: the ally team whose turn the step's reference tick is; NONE: nobody's
int32_t IntelCoverage::TurnArmy(int32_t f) {
	if (turns.empty()) {
		for (int t = 0; t < teamHandler.ActiveTeams(); ++t) {
			if (teamHandler.Team(t) == nullptr) continue;
			IC::AddArmyTurn(turns, teamHandler.AllyTeam(t), teamHandler.Team(t)->gaia);
		}
		if (turns.empty()) return NONE;
	}
	return turns[(f / state.plan.RT) % static_cast<int32_t>(turns.size())];
}

// this step's lists of slots: slice (the id bucket and the new units), turnList (the turn army's targets and the new units), freshList
void IntelCoverage::Lists(int32_t f, int32_t turn) {
	const auto& book = state.book;
	const int32_t SG = state.plan.SG, RT = state.plan.RT, fm = f % SG;
	if (RT <= 0) {
		// without army turns: one shared tick for every unit, on the steps f % SG == 0 (INT-005 v11 R3c, R3d: one phase
		// whatever the unit ids); a new unit is still decided at once
		slice.clear();
		if (fm == 0)
			for (int32_t p = 0; p < SG; ++p)
				for (const int32_t j : book.Phase(p)) slice.push_back(j);
		else
			for (const int32_t u : state.fresh)
				if (const int32_t j = book.SlotOf(u); j != 0) slice.push_back(j);
		return;
	}
	slice = book.Phase(fm);
	for (const int32_t u : state.fresh)
		if (const int32_t j = book.SlotOf(u); j != 0 && u % SG != fm) slice.push_back(j);
	turnList.clear();
	freshList.clear();
	if (turn != NONE)
		for (int32_t p = f % RT; p < SG; p += RT)
			for (const int32_t j : book.Phase(p))
				if (const FC::Row* row = IntelFactsApi::RowOf(j); row == nullptr || row->own != turn) turnList.push_back(j);
	if (state.fresh.empty()) return;
	std::vector<bool> in(static_cast<size_t>(book.Count()) + 1, false);
	for (const int32_t j : turnList) in[j] = true;
	for (const int32_t u : state.fresh) {
		const int32_t j = book.SlotOf(u);
		if (j == 0) continue;
		freshList.push_back(j);
		if (!in[j]) turnList.push_back(j);
	}
}

// alliance groups; a group that gained a member: each member's memory takes the others' records it lacks
bool IntelCoverage::Groups() {
	bool changed = false;
	groups.assign(armyCount, {});
	for (int a = 0; a < armyCount; ++a)
		for (int b = 0; b < armyCount; ++b)
			if (b == a || (b != gaia && Allied(a, b))) groups[a].push_back(b);
	for (int a = 0; a < armyCount; ++a) {
		if (!state.UpdateGroup(a, groups[a])) continue;
		changed = true;
		if (groups[a].size() <= 1) continue;
		for (const int b : groups[a]) {
			std::vector<Core::IntelMemory::Copied> copied;
			IntelMemoryApi::Get()->Union(a, b, copied);
			for (const auto& r : copied) AllyTakes(a, b, r.unit, r.dead);
		}
	}
	return changed;
}

void IntelCoverage::AllyTakes(int32_t army, int32_t from, int32_t unit, bool dead) {
	if (dead) { notes.push_back({true, army, unit, from}); return; }
	CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return;
	if (Suppressed(u, army)) {
		IntelMemoryApi::Get()->Suppress(army, unit);
		return;
	}
	const IC::Seen current = state.Remember(army, unit);
	if (current == IC::Seen::Sight) return;
	IntelDetectApi::SeenBefore(u, army, current == IC::Seen::Contact);
	SupComGhosts::Reveal(army, u, from);
}

// MAP-004 civilian_reveal: every army that is not civilian remembers the civilians' structures, as if it had seen them once
void IntelCoverage::RevealCivilians() {
	const auto Civilian = [](int t) {
		const LuaRulesParams::Params& params = teamHandler.Team(t)->modParams;
		const auto it = params.find("mch_civilian");
		const float* v = it != params.end() ? std::get_if<float>(&it->second.value) : nullptr;
		return v != nullptr && *v == 1;
	};
	std::set<int> armies;
	for (int t = 0; t < teamHandler.ActiveTeams(); ++t)
		if (t != teamHandler.GaiaTeamID() && !Civilian(t)) armies.insert(teamHandler.AllyTeam(t));
	for (int t = 0; t < teamHandler.ActiveTeams(); ++t) {
		if (t == teamHandler.GaiaTeamID() || !Civilian(t)) continue;
		for (CUnit* u : unitHandler.GetUnitsByTeam(t)) {
			if (!u->unitDef->IsImmobileUnit()) continue;
			for (const int a : armies) {
				if (a == u->allyteam || state.ArmyOf(a).Of(u->id) == IC::Seen::Sight) continue;
				if (!IntelMemoryApi::Get()->Reveal(a, u->id, *IntelMemoryApi::UnitReads())) continue;
				AllyTakes(a, NONE, u->id, false);
			}
		}
	}
}

// F.Step and F.KT1Events: the detection rule decides the units visited this step
void IntelCoverage::Detect(int32_t f, int32_t turn, bool refreshSight) {
	const auto& v = state.values;
	const IC::Plan& plan = state.plan;
	IntelDetectApi::Turn(!refreshSight && plan.RT > 0, turn);
	Core::IntelDetect::RulesT rules;
	rules.exact = true;
	rules.waterSeesSub = v.On(V::WaterSeesSub);
	rules.sonarShips = v.On(V::SonarShips);
	rules.cell = v[V::CellVision] * elmosPerMu;
	rules.rate = refreshSight ? 1 : (plan.RT > 0 ? plan.RT : plan.SG);
	IntelDetectApi::Rules(rules);
	for (int a = 0; a < armyCount; ++a) IntelDetectApi::Group(a, groups[a]);
	for (const int32_t j : refreshSight ? freshList : (plan.RT > 0 ? turnList : slice)) {
		const int32_t u = state.book.UnitAt(j);
		if (u != NONE) IntelDetectApi::UnitFlags(u, state.cloaked[j] != 0, state.fakeOf.count(u) != 0);
	}
	const std::vector<int>* ev = IntelDetectApi::Run();
	if (ev == nullptr) return;
	auto* memory = IntelMemoryApi::Get();
	for (size_t i = 0; i + EVENT <= ev->size(); i += EVENT) {
		const int32_t u = (*ev)[i], a = (*ev)[i + 1], code = (*ev)[i + EVENT - 1];
		const int32_t slot = state.book.SlotOf(u);
		const FC::Row* row = slot != 0 ? IntelFactsApi::RowOf(slot) : nullptr;
		if (row == nullptr || a < 0 || a >= armyCount) continue;
		const IC::Seen now = static_cast<IC::Seen>(code & NOW_MASK);
		IC::Army& army = state.ArmyOf(a);
		if (code >= ALSO) army.also.insert(u);
		else army.also.erase(u);
		if (army.Of(u) != now) OnState(a, u, *row, now, f, true);
		// 12-037: contact alone never discloses the def or true location to memory and its allied readers.
		memory->Watch(a, u, static_cast<Core::IntelMemory::Seen>(now), state.DefOf(row->def).canMove);
	}
}

// what a change of an army's detection of a unit does; byEvent: the detection rule set the LOS state itself
void IntelCoverage::OnState(int32_t army, int32_t unit, const FC::Row& row, IC::Seen now, int32_t f, bool byEvent) {
	const IC::Def& d = state.DefOf(row.def);
	const IC::Seen was = state.ArmyOf(army).Of(unit);
	// REQ INT-008 v2 R2: this army lost vision or omni of a jammer
	if (was == IC::Seen::Sight && d.fakes > 0 && !InGroup(army, row.own)) state.ArmReset(unit, f, stepsPerSecond);
	Core::IntelMemory::Change c;
	c.before = static_cast<Core::IntelMemory::Seen>(was);
	c.now = static_cast<Core::IntelMemory::Seen>(now);
	c.track = d.canMove && state.fakeOf.count(unit) == 0;
	c.markers = state.values[V::LastKnownFade] > 0 && !Suppressed(unitHandler.GetUnit(unit), army);
	c.x = row.px; c.z = row.pz;
	c.frame = f;
	IntelMemoryApi::Get()->OnChange(army, unit, c, *IntelMemoryApi::UnitReads());
	if (!byEvent)
		if (CUnit* u = unitHandler.GetUnit(unit)) IntelDetectApi::ApplyLos(u, army, static_cast<int>(now), was == IC::Seen::Nothing, d.canMove);
	state.Change(army, unit, now);
}

const FC::Row* IntelCoverage::JammerRow(int32_t jammer) const {
	const auto it = state.jamSlot.find(jammer);
	return it != state.jamSlot.end() && state.book.UnitAt(it->second) == jammer ? IntelFactsApi::RowOf(it->second) : nullptr;
}

// PARITY:IN6 (faf-re CAiReconDBImpl.cpp:793-800, 1360-1395): an army is shown fakes while it detects the jammer itself, by any sense
bool IntelCoverage::JammerFound(int32_t army, const IC::Army& viewer, int32_t jammer, const FC::Row* at) const {
	return !state.values.On(V::JamNeedCover) || viewer.Of(jammer) == IC::Seen::Contact || viewer.Of(jammer) == IC::Seen::Sight
		|| (at != nullptr && Sees("radar", army, at->px, at->pz));
}

Core::Targeting::FalseContact IntelCoverage::FalseContactOf(int32_t army, int32_t fake) const {
	Core::Targeting::FalseContact c;
	const auto of = state.fakeOf.find(fake);
	const auto it = state.armies.find(army);
	if (of == state.fakeOf.end() || it == state.armies.end() || static_cast<size_t>(army) >= groups.size()) return c;
	c.contact = it->second.Of(fake) == IC::Seen::Contact;
	c.known = it->second.known.count(fake) != 0;
	const CUnit* u = unitHandler.GetUnit(fake);
	if (c.contact || !c.known || u == nullptr) return c;   // the rest matters for a known one alone
	const FC::Row* at = JammerRow(of->second);
	c.jammerFound = JammerFound(army, it->second, of->second, at);
	const float x = u->pos.x, z = u->pos.z;
	c.sensed = Sees("radar", army, x, z) || Sees("omni", army, x, z) || Sees("vision", army, x, z)
		|| (at != nullptr && at->wet && Sees("sonar", army, x, z));
	return c;
}

bool IntelCoverage::OrderHoldsOn(int32_t fake) const {
	const auto of = state.fakeOf.find(fake);
	const CUnit* jammer = of != state.fakeOf.end() ? unitHandler.GetUnit(of->second) : nullptr;
	if (jammer == nullptr) return false;
	std::vector<int32_t> foes;
	for (const auto& [army, viewer] : state.armies)
		if (static_cast<size_t>(army) < groups.size() && !InGroup(army, jammer->allyteam)) foes.push_back(army);
	const FC::Row* at = JammerRow(of->second);
	return Core::Targeting::OrderHoldsFalse(foes, [&](int32_t army) { return JammerFound(army, state.armies.at(army), of->second, at); });
}

// a fake contact: never seen, a radar contact until this army knows it is fake
bool IntelCoverage::FakeShown(int32_t army, int32_t fake, const FC::Row& row) {
	const int32_t owner = row.own;
	if (InGroup(army, owner)) return false;   // REQ INT-008 v2 R4: an ally of the jammer is shown no fake
	const float x = row.px, z = row.pz;
	const int32_t j = state.fakeOf.at(fake);
	const CUnit* jammer = unitHandler.GetUnit(j);
	IC::Army& viewer = state.ArmyOf(army);
	if (viewer.known.count(fake) != 0 || jammer == nullptr || jammer->allyteam != owner) return false;
	// REQ INT-008 v2 R1/R3: only a revealing sensor covering the fake itself reveals it
	const bool revealed = globalSight[army] || x < 0 || z < 0 || x >= MapX() || z >= MapZ() || Sees("omni", army, x, z) || Sees("vision", army, x, z);
	// PARITY:IN6 :1264-1267, 1483-1493: while its jammer is found, a fake is found where radar covers it, or sonar while its jammer is
	// in the water
	const FC::Row* at = revealed ? nullptr : JammerRow(j);
	const bool covered = JammerFound(army, viewer, j, at);
	const bool heard = at != nullptr && at->wet && Sees("sonar", army, x, z);
	return viewer.ShowFake(fake, revealed, !revealed && (heard || Sees("radar", army, x, z)), covered);
}

void IntelCoverage::FakeContacts(int32_t f, int32_t army, const std::vector<int32_t>& list) {
	if (state.fakeOf.empty()) return;
	for (const int32_t slot : list) {
		const int32_t u = state.book.UnitAt(slot);
		if (u == NONE || state.fakeOf.count(u) == 0) continue;
		const FC::Row* row = IntelFactsApi::RowOf(slot);
		if (row == nullptr || row->own == army) continue;
		const IC::Seen now = FakeShown(army, u, *row) ? IC::Seen::Contact : IC::Seen::None;
		IC::Army& a = state.ArmyOf(army);
		a.also.erase(u);
		if (a.Of(u) != now) OnState(army, u, *row, now, f, false);
	}
}

static bool OnSeaBed(int32_t army, const Core::IntelMemory::Candidate& c) {
	const auto* records = IntelMemoryApi::Records(army);
	if (records == nullptr) return false;
	const auto it = records->find(c.unit);
	const UnitDef* d = it != records->end() ? unitDefHandler->GetUnitDefByID(it->second.def) : nullptr;
	return d != nullptr && !d->floatOnWater && CGround::GetHeightReal(c.x, c.z) < 0.0f;
}

// remembered structures: the seen ones' places, and records dropped when their cell is in vision again or their unit is gone
void IntelCoverage::Memory(int32_t f, int32_t army) {
	auto* memory = IntelMemoryApi::Get();
	const Group& g = groups[army];
	std::vector<int> replaced;
	memory->Structures(army, g, *IntelMemoryApi::UnitReads(), &replaced);
	for (const int unit : replaced) {
		notes.push_back({false, army, unit, NONE});
		// The visible replacement is a new blip, even though its id matches the old ghost.
		if (!blipWatches.empty()) {
			const auto watch = blipWatches.find({army, unit});
			if (watch != blipWatches.end()) watch->second.gone = true;
		}
	}
	std::vector<Core::IntelMemory::Candidate> swept;
	memory->Sweep(army, g, state.plan.SG, f % state.plan.SG, state.values[V::DeadGhostDrop] > 0, *IntelMemoryApi::UnitReads(), swept);
	for (const auto& c : swept) {
		// PARITY:IN7 (faf-re CAiReconDBImpl.cpp:670-707, 1804-1805): only sight of the place shows that it is empty, on the sea
		// bed only sight under water. Omni and radar over it clear nothing.
		if (!c.sure && !Sees(OnSeaBed(army, c) ? "water_vision" : "vision", army, c.x, c.z)) continue;
		memory->Drop(army, c.unit);
		notes.push_back({false, army, c.unit, NONE});
	}
}

// The simulation and script readers must use the same anonymous contact centre, including on first detection.
std::array<float, 2> IntelCoverage::ContactPosition(int32_t unit, float x, float z) const {
	const auto sp = state.spoof.find(unit);
	const float ce = state.values[V::CoarseCell] * elmosPerMu;
	const float tx = x + (sp != state.spoof.end() ? sp->second[0] : 0.0f), tz = z + (sp != state.spoof.end() ? sp->second[1] : 0.0f);
	return {IC::ContactCentre(tx, ce, MapX()), IC::ContactCentre(tz, ce, MapZ())};
}

// a spoofing unit's displacement, and the radar error that puts a contact on its coarse cell's centre
void IntelCoverage::SpoofAndSnap(int32_t slot) {
	const int32_t unit = state.book.UnitAt(slot);
	CUnit* u = unit != NONE ? unitHandler.GetUnit(unit) : nullptr;
	const FC::Row* row = IntelFactsApi::RowOf(slot);
	if (u == nullptr || row == nullptr) return;
	const IC::Def& d = state.DefOf(row->def);
	const auto& v = state.values;
	bool spoofs = d.spoofs;
	if (spoofs && d.spoofAsJammer && !v.On(V::JamSpoof)) { spoofs = false; state.spoof.erase(unit); }   // REQ SPC-006 v3 R4
	if (spoofs) {
		const bool active = Toggles::Active() && Toggles::Test(u->id, Core::Toggles::Cap::Intel) ?
			Toggles::Working(u->id, Core::Toggles::Cap::Intel) : u->activated;
		const bool live = !u->beingBuilt && (!d.onoff || active);
		if (!live) state.spoof.erase(unit);
		else if (state.spoof.count(unit) == 0) {
			const float dist = (d.spoof >= 0 ? d.spoof : v[V::SpoofDistance]) * elmosPerMu;
			const float angle = gsRNG.NextFloat() * TWO * math::PI;
			state.spoof[unit] = {dist * math::cos(angle), dist * math::sin(angle)};
		}
	}
	if (!v.On(V::ContactSnap) || state.contacts.count(unit) == 0) return;
	const auto centre = ContactPosition(unit, row->px, row->pz);
	const std::array<float, 2> e = {centre[0] - row->px, centre[1] - row->pz};
	const auto was = state.error.find(unit);
	if (was != state.error.end() && was->second == e) return;
	state.error[unit] = e;
	u->posErrorVector = float3(e[0] / ERROR_SIZE, 0.0f, e[1] / ERROR_SIZE);   // as Spring.SetUnitPosErrorParams
	u->posErrorDelta = ZeroVector;
	u->nextPosErrorUpdate = NEVER;
}

} // namespace KT1
