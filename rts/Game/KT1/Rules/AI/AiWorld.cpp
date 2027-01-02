/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI: see AiWorld.h. Each function is the Lua callout the gadget used, with full read.

#include "AiWorld.h"

#include <algorithm>
#include <cstring>

#include "Game/GameHelper.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameApi.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Host/MockPlayers.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/Core/Orders/AiOrder.h"
#include "Game/KT1/Rules/Abilities/AbilitiesRule.h"
#include "Game/KT1/Rules/Cargo/CargoApi.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"
#include "Game/KT1/Rules/Intel/IntelMemoryApi.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageApi.h"
#include "Game/KT1/Rules/MatchStart/MatchStartApi.h"
#include "Game/KT1/Rules/Pickup/PickupApi.h"
#include "Game/KT1/Rules/Silo/SiloApi.h"
#include "Game/KT1/Rules/Placement/PlacementApi.h"
#include "Game/KT1/Rules/UnitCap/UnitCapApi.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/Team.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/MoveTypes/MoveMath/MoveMath.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/Path/IPathManager.h"
#include "Sim/Units/BuildInfo.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/FactoryCAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Units/UnitTypes/Factory.h"
#include "System/Log/ILog.h"
#include "System/SpringMath.h"

namespace KT1::AIRules {

namespace {
const CUnit* Find(int unit) { return unit >= 0 && unit < static_cast<int>(unitHandler.MaxUnits()) ? unitHandler.GetUnit(unit) : nullptr; }
const UnitDef* Def(int def) { return unitDefHandler->GetUnitDefByID(def); }
CA::Vec Of(const float3& p) { return {p.x, p.y, p.z}; }
float3 To(const CA::Vec& p) { return {p.x, p.y, p.z}; }

const CCommandQueue* Queue(const CUnit* u) {   // Spring.GetUnitCommands: a factory's are its new units' orders
	const auto* factory = dynamic_cast<const CFactoryCAI*>(u->commandAI);
	return factory != nullptr ? &factory->newUnitCommands : &u->commandAI->commandQue;
}

std::vector<int> Ids(const std::vector<CUnit*>& units) {
	std::vector<int> out;
	out.reserve(units.size());
	for (const CUnit* u : units) out.push_back(u->id);
	return out;
}

const Core::SimHost::EventBatch& NO_EVENTS = *new Core::SimHost::EventBatch;   // leaked: mimalloc is gone at exit
SimContext Context() { return {gs->frameNum, Core::SimHost::Phase::FrameStart, Core::SimHost::IdRange::All(), NO_EVENTS, false}; }
} // namespace

int EngineWorld::Frame() { return gs->GetLuaSimFrame(); }
float EngineWorld::Height(float x, float z) { return CGround::GetHeightReal(x, z, true); }

int EngineWorld::DefOf(int unit) {
	const CUnit* u = Find(unit);
	return u != nullptr ? u->unitDef->id : CA::NONE;
}

bool EngineWorld::Dead(int unit) {
	const CUnit* u = Find(unit);
	return u == nullptr || u->isDead;
}

int EngineWorld::TeamOf(int unit) {
	const CUnit* u = Find(unit);
	return u != nullptr ? u->team : CA::NONE;
}

CA::Vec EngineWorld::Position(int unit) {
	const CUnit* u = Find(unit);
	return u != nullptr ? Of(u->pos) : CA::Vec{};
}

bool EngineWorld::BeingBuilt(int unit) {
	const CUnit* u = Find(unit);
	return u != nullptr && u->beingBuilt;
}

float EngineWorld::HealthShare(int unit) {
	const CUnit* u = Find(unit);
	return u != nullptr && u->maxHealth > 0.0f ? u->health / u->maxHealth : 1.0f;
}

float EngineWorld::BuildProgress(int unit) {
	const CUnit* u = Find(unit);
	return u != nullptr ? u->buildProgress : 0.0f;
}

bool EngineWorld::Submerged(int unit) {
	const CUnit* u = Find(unit);
	const auto* mt = u != nullptr ? dynamic_cast<const CSupComGroundMoveType*>(u->moveType) : nullptr;
	return mt != nullptr && mt->IsSubmergedOrdered();
}

std::vector<int> EngineWorld::TeamUnits(int team) { return Ids(unitHandler.GetUnitsByTeam(team)); }
std::vector<int> EngineWorld::AllUnits() { return Ids(unitHandler.GetActiveUnits()); }

std::vector<int> EngineWorld::UnitsIn(float x, float z, float radius, int team) {
	const float r2 = radius * radius;
	QuadFieldQuery q;
	quadField.GetUnitsExactMid(q, float3(x - radius, 0.0f, z - radius), float3(x + radius, 0.0f, z + radius));
	std::vector<int> out;
	for (const CUnit* u : *q.units) {
		if ((team != CA::NONE && u->team != team) || Fakes::Is(u)) continue;   // DS-000182: as the Lua's filtered unit lists
		if (u->midPos.SqDistance2D(float3{x, 0.0f, z}) <= r2) out.push_back(u->id);
	}
	return out;
}

std::vector<CA::Salvage> EngineWorld::SalvageNear(int unit, float radius) {
	const CUnit* u = Find(unit);
	if (u == nullptr || !u->unitDef->canReclaim) return {};
	QuadFieldQuery query;
	quadField.GetFeaturesExact(query, u->pos, radius, false);
	std::vector<CA::Salvage> out;
	const int base = static_cast<int>(unitHandler.MaxUnits());
	for (const CFeature* f : *query.features) {
		if (!f->def->reclaimable || f->reclaimLeft <= 0 || f->resurrectProgress > 0 || f->isRepairingBeforeResurrect) continue;
		if (!f->IsInLosForAllyTeam(u->allyteam)) continue;
		out.push_back({base + f->id, f->pos.x, f->pos.z, f->resources.metal, f->resources.energy});
	}
	return out;
}

namespace {
CA::Order OrderOf(const ::Command& c) {
	CA::Order out;
	out.id = c.GetID();
	out.tag = static_cast<int>(c.GetTag());
	out.hasParam = c.GetNumParams() > 0;
	out.param = out.hasParam ? c.GetParam(0) : 0.0f;
	out.internal = c.IsInternalOrder();
	return out;
}
} // namespace

int EngineWorld::CommandCount(int unit) {
	const CUnit* u = Find(unit);
	return u != nullptr ? static_cast<int>(Queue(u)->size()) : CA::NONE;
}

bool EngineWorld::FirstCommand(int unit, CA::Order& out) {
	const CUnit* u = Find(unit);
	if (u == nullptr || Queue(u)->empty()) return false;
	out = OrderOf(Queue(u)->front());
	return true;
}

bool EngineWorld::FirstGiven(int unit, CA::Order& out) {
	const CUnit* u = Find(unit);
	if (u == nullptr) return false;
	for (const ::Command& c : *Queue(u)) {
		if (c.IsInternalOrder()) continue;
		out = OrderOf(c);
		return true;
	}
	return false;
}

bool EngineWorld::Paused(int unit) {
	const CUnit* u = Find(unit);
	return u != nullptr && !u->commandAI->commandQue.empty() && u->commandAI->commandQue.front().GetID() == CMD_WAIT;
}

bool EngineWorld::Barred(int def, int team) { return EcoFrameApi::NeedsHQ(def, team); }
bool EngineWorld::MayMake(int factory, int def, int team) { return EcoFrameApi::FactoryMayBuild(factory, def, team); }

int EngineWorld::FactoryCommandCount(int unit) {
	const CUnit* u = Find(unit);
	const auto* factory = u != nullptr ? dynamic_cast<const CFactoryCAI*>(u->commandAI) : nullptr;
	return factory != nullptr ? static_cast<int>(factory->commandQue.size()) : 0;
}

int EngineWorld::Building(int unit) {
	const CUnit* u = Find(unit);
	const auto* builder = dynamic_cast<const CBuilder*>(u);
	if (builder != nullptr && builder->curBuild != nullptr) return builder->curBuild->id;
	const auto* factory = dynamic_cast<const CFactory*>(u);
	return factory != nullptr && factory->curBuild != nullptr ? factory->curBuild->id : CA::NONE;
}

int EngineWorld::Transporter(int unit) {
	const CUnit* u = Find(unit);
	return u != nullptr && u->transporter != nullptr ? u->transporter->id : CA::NONE;
}

float EngineWorld::Speed(int unit) {
	const CUnit* u = Find(unit);
	return u != nullptr ? u->speed.w : 0.0f;
}

bool EngineWorld::ScriptMoved(int unit) {
	const CUnit* u = Find(unit);
	return u != nullptr && u->UsingScriptMoveType();
}

bool EngineWorld::InLos(int unit, int ally) {
	const CUnit* u = Find(unit);
	return u != nullptr && (u->losStatus[ally] & LOS_INLOS) != 0;
}

CA::Sight EngineWorld::Seen(int unit, int ally) {
	if (IntelCoverageApi::Active()) {
		if (!IntelCoverageApi::HasArmy(ally)) return CA::Sight::NoTable;
		const char* name = IntelCoverageApi::StateName(ally, unit);
		return name != nullptr && std::strcmp(name, "seen") == 0 ? CA::Sight::Seen : CA::Sight::Other;
	}
	return CA::Sight::NoTable;
}

std::string EngineWorld::SightName(int unit, int ally) {
	if (IntelCoverageApi::Active()) {
		const char* name = IntelCoverageApi::StateName(ally, unit);
		return name != nullptr ? name : "nil";
	}
	return "nil";
}

std::vector<CA::MemoryRecord> EngineWorld::Memory(int ally) {
	std::vector<CA::MemoryRecord> out;
	const auto* records = IntelMemoryApi::Records(ally);
	if (records == nullptr) return out;
	out.reserve(records->size());
	for (const auto& [u, m] : *records) out.push_back({u, m.x, m.z, m.def, m.dead});
	return out;
}

bool EngineWorld::SuiteAllows(int unit, int def) {
	const auto* abilities = Abilities::Find();
	return !abilities || abilities->BuildCommandAllowed(unit, def, false);
}

bool EngineWorld::TestBuild(int def, const CA::Vec& p) {
	BuildInfo bi;
	bi.buildFacing = 0;
	bi.def = Def(def);
	if (bi.def == nullptr) return false;
	bi.pos = To(p);
	bi.pos = CGameHelper::Pos2BuildPos(bi, true);
	CFeature* feature = nullptr;
	return CGameHelper::TestUnitBuildSquare(bi, feature, -1, true) > 0;   // every army's sight
}

CA::Vec EngineWorld::BuildPos(int def, const CA::Vec& p) {
	return Of(CGameHelper::Pos2BuildPos({Def(def), To(p), FACING_SOUTH}, true));
}

// PARITY:10-019: the original's AI skips a site that overlaps one already queued by any of its builders
// (the same structure at the same spot is a shared build, not a clash)
bool EngineWorld::PlacementRefuses(int def, const CA::Vec& p, int team) {
	if (Placement::SiteRefused(def, p.x, p.z, 0)) return true;
	return Placement::OverQueuedSite(def, p.x, p.z, 0, team, [](int) { return false; }) != nullptr;
}

bool EngineWorld::RequestPath(const std::string& move, const CA::Vec& from, const CA::Vec& to, float radius, std::vector<CA::Vec>& out) {
	const MoveDef* md = moveDefHandler.GetMoveDefByName(move);
	if (md == nullptr) return false;
	const unsigned int id = pathManager->RequestPath(nullptr, md, To(from), To(to), radius, true, true);
	if (id == 0) return false;
	std::vector<float3> points;
	std::vector<int> parts;
	pathManager->GetPathWayPoints(id, points, parts);
	for (const float3& p : points) out.push_back(Of(p));
	pathManager->DeletePath(id);   // the Lua's path object goes when it is collected
	return true;
}

bool EngineWorld::CanStand(int def, const CA::Vec& p) {   // Spring.TestMoveOrder(def, x, y, z, 0, 0, 0, true, false, true)
	const UnitDef* ud = Def(def);
	if (ud == nullptr || ud->pathType == -1u) return false;
	const MoveDef* md = moveDefHandler.GetMoveDefByPathType(ud->pathType);
	if (md == nullptr) return !ud->IsImmobileUnit();
	const float3 pos = To(p);
	MoveTypes::CheckCollisionQuery query(md, pos);
	return md->TestMoveSquare(query, pos, ZeroVector, true, false, true);
}

// A commander's original home can now contain a structure. This check
// must use current occupancy, unlike the cached terrain-only landing test.
bool EngineWorld::CanStop(int def, const CA::Vec& p) {
	const UnitDef* ud = Def(def);
	if (ud == nullptr || ud->pathType == -1u) return false;
	const MoveDef* md = moveDefHandler.GetMoveDefByPathType(ud->pathType);
	if (md == nullptr || p.x < md->xsizeh * SQUARE_SIZE || p.z < md->zsizeh * SQUARE_SIZE
			|| p.x >= (mapDims.mapx - md->xsizeHi) * SQUARE_SIZE || p.z >= (mapDims.mapy - md->zsizeHi) * SQUARE_SIZE) return false;
	const auto& area = Core::TerrainTypes::PathBounds();
	if (area.bounded && !area.Fits(p.x, p.z, std::max(md->xsize, md->zsize) * SQUARE_SIZE)) return false;
	const float3 pos = To(p);
	MoveTypes::CheckCollisionQuery query(md, pos);
	return md->TestMoveSquare(query, pos, ZeroVector, true, true, false);
}

// PARITY:DS-000215: the KT1 economy's own rates; it does not fill the engine's income and expense counters
CA::Store EngineWorld::Mass(int team) {
	const CTeam* t = teamHandler.Team(team);
	return {t->res.metal, t->resStorage.metal, Income(team, true), Economy::RequestedRate(Context(), team).m};
}

CA::Store EngineWorld::Energy(int team) {
	const CTeam* t = teamHandler.Team(team);
	return {t->res.energy, t->resStorage.energy, Income(team, false), Economy::RequestedRate(Context(), team).e};
}

float EngineWorld::Income(int team, bool mass) {
	return Economy::Income(Context(), team, mass ? Core::Economy::MASS : Core::Economy::ENERGY);
}

// PARITY:DS-000216: the match's cap for the army (lobby option, shares of the defeated); the engine's own limit is far higher
int EngineWorld::UnitLimit(int team) {
	float used = 0, limit = 0;
	if (UnitCapApi::Use(team, used, limit)) return static_cast<int>(limit);
	return teamHandler.Team(team)->GetMaxUnits();
}
float EngineWorld::UnitsUsed(int team) {
	float used = 0, limit = 0;
	if (UnitCapApi::Use(team, used, limit)) return used;
	return static_cast<float>(unitHandler.GetUnitsByTeam(team).size());
}
int EngineWorld::AllyOf(int team) { return teamHandler.AllyTeam(team); }
bool EngineWorld::Allied(int a, int b) {
	return teamHandler.IsValidTeam(a) && teamHandler.IsValidTeam(b) && teamHandler.AlliedTeams(b, a);   // the callout's argument order
}

std::vector<int> EngineWorld::Teams() {
	std::vector<int> out;
	for (int t = 0; t < teamHandler.ActiveTeams(); ++t) out.push_back(t);
	return out;
}

int EngineWorld::Gaia() { return teamHandler.GaiaTeamID(); }
std::string EngineWorld::Side(int team) { return teamHandler.Team(team)->GetSideName(); }
CA::Vec EngineWorld::StartPos(int team) { return Of(teamHandler.Team(team)->GetStartPos()); }

bool EngineWorld::GivenStart(int team, float& x, float& z) {
	float y = 0;
	return MatchStartApi::Spawned(team, x, y, z);
}

int EngineWorld::Random(int n) {
	const int r = 1 + static_cast<int>(gsRNG.NextInt(n));
	if (trace) LOG("[AITRACE] f=%d rnd n=%d r=%d", gs->GetLuaSimFrame(), n, r);
	return r;
}

float EngineWorld::Exp(float x) { return math::exp(x); }
float EngineWorld::Cos(float x) { return math::cos(x); }
float EngineWorld::Sin(float x) { return math::sin(x); }

bool EngineWorld::Give(int unit, int cmd, const std::vector<float>& params, int opts) {
	CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return false;
	if (trace) {
		std::string list;
		for (const float p : params) {
			char b[40];
			std::snprintf(b, sizeof b, "%s%.9g", list.empty() ? "" : ",", static_cast<double>(p));   // KT1 lint: allow double printf's argument
			list += b;
		}
		LOG("[AITRACE] f=%d o u=%d c=%d p=%s opt=%d", gs->GetLuaSimFrame(), unit, cmd, list.c_str(), opts);
	}
	::Command c(cmd, static_cast<unsigned char>(opts));
	for (const float p : params) c.PushParam(p);
	if (MockPlayers::Give(unit, c)) return true;    // a mock player's order goes over the network
	const Core::Orders::AiOrder chosen(unit);
	u->commandAI->GiveCommand(c, -1, true, true);   // as Spring.GiveOrderToUnit gives it
	return true;
}

void EngineWorld::AddExtra(int unit, float mass, float energy) { Economy::AddExtra(Context(), unit, {mass, energy}); }
void EngineWorld::SetBuildRate(int unit, float k) {
	CUnit* u = unit >= 0 && unit < static_cast<int>(unitHandler.MaxUnits()) ? unitHandler.GetUnit(unit) : nullptr;
	auto* b = dynamic_cast<CBuilder*>(u);
	auto* f = dynamic_cast<CFactory*>(u);
	if (!b && !f) return;
	// Settlement and construction read work per second. Recoil stores work per frame.
	const float speed = Economy::Rate(Context(), unit, u->unitDef->buildSpeed) * k;
	EcoFrameApi::BuildSpeed(unit, speed);
	if (b) b->buildSpeed = speed * INV_GAME_SPEED;
	else f->buildSpeed = speed * INV_GAME_SPEED;
}

void EngineWorld::SelectLoad(int transport, const std::vector<int>& cands, std::vector<int>& taken, std::vector<int>& left) {
	const std::vector<int32_t> list(cands.begin(), cands.end());
	std::vector<int32_t> t, l;
	Cargo::SelectLoad(transport, list, t, l);
	taken.assign(t.begin(), t.end());
	left.assign(l.begin(), l.end());
}

float EngineWorld::SiloStore(int unit) { return SiloApi::Active() ? SiloApi::Store(unit) : -1.0f; }

std::vector<int> EngineWorld::UpgradeTasks() { return EcoFrameApi::Active() ? EcoFrameApi::UpgradeUnits() : std::vector<int>(); }
bool EngineWorld::Upgrading(int unit) { return EcoFrameApi::Active() && EcoFrameApi::Upgrading(unit); }

std::string EngineWorld::Dropped(int unit) { return PickupApi::Dropped(unit); }

void EngineWorld::Emit(const CA::Event& e) {
	if (trace) LOG("%s", CA::TraceText(e).c_str());
	events.push_back(e);
}

void EngineWorld::Log(const std::string& line) { LOG("%s", line.c_str()); }

} // namespace KT1::AIRules
