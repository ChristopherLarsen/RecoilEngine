/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI: see AiWorld.h. Each function is the Lua callout the gadget used, with full read.

#include "AiWorld.h"

#include <algorithm>
#include <cstring>

#include "Game/GameHelper.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameApi.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/Rules/Cargo/CargoApi.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"
#include "Game/KT1/Rules/Intel/IntelMemoryApi.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageApi.h"
#include "Game/KT1/Rules/Pickup/PickupRule.h"
#include "Game/KT1/Rules/Silo/SiloApi.h"
#include "Game/KT1/Rules/Placement/PlacementApi.h"
#include "Lua/LuaUtils.h"
#include "Map/Ground.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/Team.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/MoveTypes/MoveMath/MoveMath.h"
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

void EngineWorld::HoldTable(lua_State* L, Table t, int index) {
	int& ref = refs[static_cast<size_t>(t)];
	ref = NO_TABLE;
	if (!lua_istable(L, index)) return;
	lua_pushvalue(L, index);
	ref = luaL_ref(L, LUA_REGISTRYINDEX);
}

bool EngineWorld::Push(Table t) {
	const int ref = refs[static_cast<size_t>(t)];
	if (lua == nullptr || ref == NO_TABLE) return false;
	lua_rawgeti(lua, LUA_REGISTRYINDEX, ref);
	if (lua_istable(lua, -1)) return true;
	lua_pop(lua, 1);
	return false;
}

std::string EngineWorld::Text(Table t, int key) {
	if (!Push(t)) return "nil";
	lua_rawgeti(lua, -1, key);
	std::string out = "nil";
	if (lua_isboolean(lua, -1)) out = lua_toboolean(lua, -1) ? "true" : "false";
	else if (lua_isstring(lua, -1)) out = lua_tostring(lua, -1);
	lua_pop(lua, 2);
	return out;
}

int EngineWorld::Frame() { return gs->frameNum; }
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

float EngineWorld::BuildProgress(int unit) {
	const CUnit* u = Find(unit);
	return u != nullptr ? u->buildProgress : 0.0f;
}

std::vector<int> EngineWorld::TeamUnits(int team) { return Ids(unitHandler.GetUnitsByTeam(team)); }
std::vector<int> EngineWorld::AllUnits() { return Ids(unitHandler.GetActiveUnits()); }

std::vector<int> EngineWorld::UnitsIn(float x, float z, float radius, int team) {
	const float r2 = radius * radius;
	QuadFieldQuery q;
	quadField.GetUnitsExact(q, float3(x - radius, 0.0f, z - radius), float3(x + radius, 0.0f, z + radius));
	std::vector<int> out;
	for (const CUnit* u : *q.units) {
		if (team != CA::NONE && u->team != team) continue;
		if (u->midPos.SqDistance2D(float3{x, 0.0f, z}) <= r2) out.push_back(u->id);
	}
	return out;
}

int EngineWorld::CommandCount(int unit) {
	const CUnit* u = Find(unit);
	return u != nullptr ? static_cast<int>(Queue(u)->size()) : CA::NONE;
}

bool EngineWorld::FirstCommand(int unit, CA::Order& out) {
	const CUnit* u = Find(unit);
	if (u == nullptr || Queue(u)->empty()) return false;
	const ::Command& c = Queue(u)->front();
	out.id = c.GetID();
	out.hasParam = c.GetNumParams() > 0;
	out.param = out.hasParam ? c.GetParam(0) : 0.0f;
	return true;
}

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
	if (!Push(Table::IntelState)) return CA::Sight::NoTable;
	lua_rawgeti(lua, -1, ally);
	CA::Sight s = CA::Sight::NoTable;
	int pops = 2;   // DESIGN: the Lua's
	if (lua_istable(lua, -1)) {
		lua_rawgeti(lua, -1, unit);
		++pops;
		s = lua_type(lua, -1) == LUA_TSTRING && std::strcmp(lua_tostring(lua, -1), "seen") == 0 ? CA::Sight::Seen : CA::Sight::Other;
	}
	lua_pop(lua, pops);
	return s;
}

std::string EngineWorld::SightName(int unit, int ally) {
	if (IntelCoverageApi::Active()) {
		const char* name = IntelCoverageApi::StateName(ally, unit);
		return name != nullptr ? name : "nil";
	}
	if (!Push(Table::IntelState)) return "nil";
	lua_rawgeti(lua, -1, ally);
	std::string out = "nil";
	int pops = 2;   // DESIGN: the Lua's
	if (lua_istable(lua, -1)) {
		lua_rawgeti(lua, -1, unit);
		++pops;
		if (lua_isstring(lua, -1)) out = lua_tostring(lua, -1);
	}
	lua_pop(lua, pops);
	return out;
}

std::vector<CA::MemoryRecord> EngineWorld::Memory(int ally) {
	std::vector<CA::MemoryRecord> out;
	const auto* records = IntelMemoryApi::Records(ally);
	if (records == nullptr) return out;
	out.reserve(records->size());
	for (const auto& [u, m] : *records) out.push_back({u, m.x, m.z, m.def, m.dead});
	return out;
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

bool EngineWorld::PlacementRefuses(int def, const CA::Vec& p) { return Placement::SiteRefused(def, p.x, p.z, 0); }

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

CA::Store EngineWorld::Mass(int team) {
	const CTeam* t = teamHandler.Team(team);
	return {t->res.metal, t->resStorage.metal, t->resPrevIncome.metal, t->resPrevExpense.metal};
}

CA::Store EngineWorld::Energy(int team) {
	const CTeam* t = teamHandler.Team(team);
	return {t->res.energy, t->resStorage.energy, t->resPrevIncome.energy, t->resPrevExpense.energy};
}

float EngineWorld::Income(int team, bool mass) {
	return Economy::Income(Context(), team, mass ? Core::Economy::MASS : Core::Economy::ENERGY);
}

int EngineWorld::UnitLimit(int team) { return teamHandler.Team(team)->GetMaxUnits(); }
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
	const auto it = starts.find(team);
	if (it == starts.end()) return false;
	x = it->second.first;
	z = it->second.second;
	return true;
}

int EngineWorld::Random(int n) {
	const int r = 1 + static_cast<int>(gsRNG.NextInt(n));
	if (trace) LOG("[AITRACE] f=%d rnd n=%d r=%d", gs->frameNum, n, r);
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
		LOG("[AITRACE] f=%d o u=%d c=%d p=%s opt=%d", gs->frameNum, unit, cmd, list.c_str(), opts);
	}
	::Command c(cmd, static_cast<unsigned char>(opts));
	for (const float p : params) c.PushParam(p);
	u->commandAI->GiveCommand(c, -1, true, true);   // as Spring.GiveOrderToUnit gives it
	return true;
}

void EngineWorld::SetExtra(int unit, float mass, float energy) { Economy::SetExtra(Context(), unit, {mass, energy}); }

void EngineWorld::SelectLoad(int transport, const std::vector<int>& cands, std::vector<int>& taken, std::vector<int>& left) {
	const std::vector<int32_t> list(cands.begin(), cands.end());
	std::vector<int32_t> t, l;
	Cargo::SelectLoad(transport, list, t, l);
	taken.assign(t.begin(), t.end());
	left.assign(l.begin(), l.end());
}

float EngineWorld::SiloStore(int unit) {
	if (SiloApi::Active()) return SiloApi::Store(unit);
	if (!Push(Table::Silos)) return -1;
	lua_rawgeti(lua, -1, unit);
	float store = -1;
	int pops = 2;   // DESIGN: the Lua's
	if (lua_istable(lua, -1)) {
		lua_pushstring(lua, "store");
		lua_rawget(lua, -2);
		++pops;
		store = lua_isnumber(lua, -1) ? static_cast<float>(lua_tonumber(lua, -1)) : 0.0f;
	}
	lua_pop(lua, pops);
	return store;
}

std::vector<int> EngineWorld::UpgradeTasks() {
	if (EcoFrameApi::Active()) return EcoFrameApi::UpgradeUnits();
	std::vector<int> out;
	if (!Push(Table::UpgradeTasks)) return out;
	lua_pushnil(lua);
	while (lua_next(lua, -2) != 0) {
		if (lua_type(lua, -2) == LUA_TNUMBER) out.push_back(lua_toint(lua, -2));
		lua_pop(lua, 1);
	}
	lua_pop(lua, 1);
	std::sort(out.begin(), out.end());
	return out;
}

bool EngineWorld::Upgrading(int unit) {
	if (EcoFrameApi::Active()) return EcoFrameApi::Upgrading(unit);
	if (!Push(Table::UpgradeTasks)) return false;
	lua_rawgeti(lua, -1, unit);
	const bool on = lua_toboolean(lua, -1) != 0;
	lua_pop(lua, 2);
	return on;
}

std::string EngineWorld::Dropped(int unit) {
	const Pickup* p = Pickup::Find();
	if (p == nullptr) return Text(Table::Dropped, unit);
	const auto it = p->state.dropped.find(unit);
	return it != p->state.dropped.end() ? it->second : "nil";
}

void EngineWorld::Emit(const CA::Event& e) {
	if (trace) LOG("%s", CA::TraceText(e).c_str());
	events.push_back(e);
}

void EngineWorld::Log(const std::string& line) { LOG("%s", line.c_str()); }

} // namespace KT1::AIRules
