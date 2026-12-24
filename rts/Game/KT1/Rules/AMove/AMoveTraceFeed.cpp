/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AMove: the trace's engine side (AMoveTraceFeed.h). The shadow's reads are EnginePort's; its own steps and its path
// are the Lua's (a second pathfinder request could change the answer the Lua then gets).

#include "AMoveTraceFeed.h"

#include <map>
#include <memory>

#include "AMoveRuntime.h"
#include "Game/KT1/Core/AMove/AMoveTrace.h"
#include "Game/KT1/Host/KT1Trace.h"
#include "Game/KT1/Rules/Orders/OrdersInternal.h"
#include "Game/KT1/Rules/Targeting/TargetingApi.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/GroundMoveType.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1::AMove {

namespace {

namespace CA = Core::AMove;
namespace CO = Core::Orders;

constexpr const char* SYSTEM = "AMove";
constexpr int ARG_TAG = 2, ARG_X = 3, ARG_Y = 4, ARG_Z = 5, ARG_PATH = 6;   // DESIGN: TraceStart's arguments

class ShadowPort final : public CA::Port {
public:
	std::map<CA::UnitId, CA::StepOrder> own;     // the Lua's ours[u] of the task units, this walk
	std::vector<CA::Point> path;                 // the Lua's, this start

	bool Valid(CA::UnitId u) override { return engine.Valid(u); }
	bool Position(CA::UnitId u, float& x, float& z) override { return engine.Position(u, x, z); }
	float Height(CA::UnitId u) override { return engine.Height(u); }
	const CO::DefFacts& Facts(CA::UnitId u) override { return engine.Facts(u); }
	int32_t AllyOf(CA::UnitId u) override { return engine.AllyOf(u); }
	bool HoldsFire(CA::UnitId u) override { return engine.HoldsFire(u); }
	bool HeldByScript(CA::UnitId u) override { return engine.HeldByScript(u); }
	CA::FrontOrder Front(CA::UnitId u) override { return engine.Front(u); }
	CA::StepOrder OwnStepOf(CA::UnitId u) override {
		const auto it = own.find(u);
		return it == own.end() ? CA::StepOrder{} : it->second;
	}
	int32_t ScanSteps(CA::UnitId u) override { return engine.ScanSteps(u); }
	CA::Engaged Engage(CA::UnitId u, CA::UnitId t, bool noLine, int32_t only) override { return engine.Engage(u, t, noLine, only); }
	CA::EngagedPair Engage2(CA::UnitId u, CA::UnitId t) override { return engine.Engage2(u, t); }
	bool BestKey(CA::UnitId u, CA::UnitId t, int32_t& group, int32_t& rank) override { return engine.BestKey(u, t, group, rank); }
	void Seen(int32_t ally, std::vector<CA::SeenUnit>& out) override { engine.Seen(ally, out); }
	CA::Sight SightOf(int32_t ally, CA::UnitId e) override { return engine.SightOf(ally, e); }
	void Friends(CA::UnitId b, float x, float z, float r, std::vector<CA::Friend>& out) override { engine.Friends(b, x, z, r, out); }
	void Wrecks(float x, float z, float r, std::vector<CA::Wreck>& out) override { engine.Wrecks(x, z, r, out); }
	void Path(CA::UnitId, const CA::Goal&, std::vector<CA::Point>& out) override { out = path; }

	void MoveGoal(CA::UnitId, float, float, float) override {}
	void DriveTo(CA::UnitId, const CA::Goal&) override {}
	void RemoveOrder(CA::UnitId, uint32_t) override {}
	void DropOwnStep(CA::UnitId) override {}
	void InsertStep(CA::UnitId, CO::OwnKind, int32_t) override {}
	// whether the engine would take the cap: only a ground move type has the member
	bool SetMaxSpeed(CA::UnitId u, float) override {   // KT1 lint: allow direct-write the shadow writes nothing
		const CUnit* unit = (u < 0) ? nullptr : unitHandler.GetUnit(u);
		return unit != nullptr && dynamic_cast<const CGroundMoveType*>(unit->moveType) != nullptr;
	}
	void ShowMode(CA::UnitId, CA::Mode, CA::UnitId) override {}

private:
	EnginePort engine;
};

// The running data set's values, given at Watch: the native config holds the design ones until the Lua hands its own, and
// in a recording nothing else does. 0: none given.
struct Handed {
	float arrivalMu = 0;          // CV.move.arrival_radius
	float repairThreshold = 0;    // V.ord.patrol_repair_threshold
};
Handed handed;

struct Shadow {
	Shadow() : port(world, Orders::Internal::Defs()) {}
	CA::State state;
	CA::Params params;
	CO::PatrolConfig patrol;
	CA::Scratch scratch;
	ShadowPort world;
	CA::RecordPort port;
};

std::unique_ptr<Shadow>& Instance() {
	static std::unique_ptr<Shadow> shadow;
	return shadow;
}

// the shadow, made at the first call: its init row goes first
Shadow& Get() {
	std::unique_ptr<Shadow>& s = Instance();
	if (s != nullptr) return *s;
	s = std::make_unique<Shadow>();
	CA::TraceInit init;
	CO::OrdersConfig config = Orders::Internal::Config();
	if (handed.arrivalMu > 0) config.arrival_radius_mu = handed.arrivalMu;
	if (handed.repairThreshold > 0) config.patrol.repair_threshold = handed.repairThreshold;
	init.defs = Orders::Internal::Defs();
	// the defaults of AMoveConfig, which data/kt1/amove.json holds too
	init.params = CA::MakeParams(config, CO::AMoveConfig{}, init.defs);
	init.patrol = config.patrol;
	init.maxUnits = static_cast<int32_t>(unitHandler.MaxUnits());
	init.allyTeams = teamHandler.ActiveAllyTeams();
	s->params = init.params;
	s->patrol = init.patrol;
	s->state.Init(init.maxUnits, init.allyTeams, init.params);
	Core::Trace::Bytes row;
	CA::Put(row, init);
	Trace::Input(SYSTEM, "init", row.View());
	return *s;
}

bool Recording(lua_State* L) {
	return CLuaHandle::GetHandleSynced(L) && Trace::On(SYSTEM) && Live() == nullptr && Targeting::Active();
}

void Feed(Shadow& s, CA::Call call) {
	call.now = gs->frameNum;
	Core::Trace::Bytes row;
	CA::Put(row, call);
	s.port.Begin(row);
	CA::Walker w{s.state, s.port, s.params, s.patrol, s.scratch, call.now};
	CA::RunCall(w, call);
	Trace::Input(SYSTEM, "call", row.View());
}

// the numbers of the list at `arg`
template<class F> void Numbers(lua_State* L, int arg, F&& take) {
	luaL_checktype(L, arg, LUA_TTABLE);
	for (int i = 1;; ++i) {
		lua_rawgeti(L, arg, i);
		const bool more = lua_isnumber(L, -1);
		if (more) take(i - 1, lua_tofloat(L, -1));
		lua_pop(L, 1);
		if (!more) return;
	}
}

// Watch([arrival radius in map units, patrol repair threshold]) -> recording
int LWatch(lua_State* L) {
	if (CLuaHandle::GetHandleSynced(L)) {   // the gadget's values: an unsynced caller gives none
		handed.arrivalMu = static_cast<float>(luaL_optnumber(L, 1, 0));
		handed.repairThreshold = static_cast<float>(luaL_optnumber(L, 2, 0));
	}
	const bool on = Recording(L);
	lua_pushboolean(L, on);
	return 1;
}

int LWalk(lua_State* L) {
	if (!Recording(L)) return 0;
	Shadow& s = Get();
	CA::Call call;
	call.kind = CA::CallKind::Walk;
	Numbers(L, 1, [&](int, float v) { call.changed.push_back(static_cast<CA::UnitId>(v)); });
	s.world.own.clear();
	CA::UnitId unit = CO::NO_UNIT;
	CA::StepOrder step;
	Numbers(L, 2, [&](int i, float v) {   // DESIGN: triples: unit, tag, kind
		if (i % 3 == 0) unit = static_cast<CA::UnitId>(v);                          // DESIGN: the triple's places
		else if (i % 3 == 1) step.tag = static_cast<uint32_t>(v);                   // DESIGN
		else {
			step.kind = static_cast<CO::OwnKind>(static_cast<int>(v));
			s.world.own[unit] = step;
			call.own.push_back(unit);
		}
	});
	Feed(s, call);
	return 0;
}

int LStart(lua_State* L) {
	if (!Recording(L)) return 0;
	Shadow& s = Get();
	CA::Call call;
	call.kind = CA::CallKind::Start;
	call.unit = luaL_checkint(L, 1);
	call.tag = static_cast<uint32_t>(luaL_checkint(L, ARG_TAG));
	call.goal = {luaL_checkfloat(L, ARG_X), luaL_checkfloat(L, ARG_Y), luaL_checkfloat(L, ARG_Z)};
	s.world.path.clear();
	Numbers(L, ARG_PATH, [&](int i, float v) {
		if (i % 2 == 0) s.world.path.push_back({v, 0});   // DESIGN: the trace's byte format
		else s.world.path.back().z = v;
	});
	Feed(s, call);
	return 0;
}

int Plain(lua_State* L, CA::CallKind kind, CA::UnitId unit) {
	CA::Call call;
	call.kind = kind;
	call.unit = unit;
	Feed(Get(), call);
	return 0;
}

int LCap(lua_State* L) { return Recording(L) ? Plain(L, CA::CallKind::Cap, CO::NO_UNIT) : 0; }
int LDied(lua_State* L) { return Recording(L) ? Plain(L, CA::CallKind::Died, luaL_checkint(L, 1)) : 0; }
int LRows(lua_State* L) { return Recording(L) ? Plain(L, CA::CallKind::Rows, CO::NO_UNIT) : 0; }

} // namespace

void PushAMoveTrace(lua_State* L) {
	LuaPushRawNamedCFunc(L, "Watch", LWatch);
	LuaPushRawNamedCFunc(L, "TraceWalk", LWalk);
	LuaPushRawNamedCFunc(L, "TraceStart", LStart);
	LuaPushRawNamedCFunc(L, "TraceCap", LCap);
	LuaPushRawNamedCFunc(L, "TraceDied", LDied);
	LuaPushRawNamedCFunc(L, "TraceRows", LRows);
}

void ResetShadow() { Instance().reset(); }

} // namespace KT1::AMove
