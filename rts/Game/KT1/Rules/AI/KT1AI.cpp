/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: AI (version 1). The computer opponent (REQ AI-001 to AI-019): ai_kardashev.lua's rules as the Lua had them
// (LUA-FREE family AI).
//
// Replaces:   the rules of LuaRules/Gadgets/ai_kardashev.lua, gamedata/ai_jobs.lua and gamedata/ai_roles.lua (the Lua is
//             deleted): the gadget hands its call-ins over (same call-in, same layer 10) and keeps GG.AI as a bridge
// Switch:     mod option kt1_ai = 0 / 1; on where the archive has gamedata/kt1/defaults/ai-v1.txt. No check mode: it feeds
//             back into what it reads. It needs Economy, IntelMemory and Placement on (the gadget plays nothing without)
// Config:     data/kt1/ai.json (roles, base mix, counters: AiConfigData.h) and the game's AI tables that differ by data set
//             or option, handed over by the gadget at Initialize (docs/engine/rules/ai.md)
// Phases:     none: the gadget's call-ins drive it
// State:      Core/AI/AiState.h
// Saved game: Persist::Saved, Core/AI/AiSave.cpp
// Writes:     orders (as Spring.GiveOrderToUnit), the economy's extra production (Economy API), log lines
// Trace:      mod option kt1_ai_trace = 1: every order, event and random draw, "[AITRACE] ..."
// Lua (synced handles only), called by ai_kardashev.lua; a call-in answers whether events wait for Take():
//   Init(config)  NeedsMatch(frame)  Match(match)  GameFrame(f)  UnitFromFactory(factory, team)  UnitIdle(u, def, team)
//   UnitFinished(u, def, team)  UnitDamaged(u, def, team, attacker, attackerDef, attackerTeam)  UnitDestroyed(u, team)
//   Take() -> the events since, GG.AI.events entries        Teams() -> { [team] = { sx, sz, ... } }
//   Waves(team) -> { { id, units }, ... }    Counts(team)    Paths() -> { frame, used, size, queries, hits, pending }
// Determinism: unit tables in ascending unit id, lists in the engine's own order (the Lua's); the synced random draws of the
//             Lua, in its order.
// Doc:        game-build docs/engine/rules/ai.md

#include <string>

#include "AiConfigLua.h"
#include "AiApi.h"
#include "AiWorld.h"

#include "Game/GameSetup.h"
#include "Game/KT1/Core/AI/AiBrain.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Cargo/CargoApi.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "System/TimeProfiler.h"

namespace KT1 {
namespace {

namespace CA = Core::AI;
constexpr const char* NAME = "AI";
constexpr const char* TRACE = "kt1_ai_trace";

class AIRule : public Rule {
public:
	AIRule() : Rule({NAME, 1, true, "LuaRules/Gadgets/ai_kardashev.lua", false, false, false, Core::Registry::Persist::Saved}) {}

	void Start() override {
		brain.state = {};
		brain.MatchGone();
		loaded = false;
		ready = false;
		world.ForgetTables();
		world.events.clear();
		world.starts.clear();
		const auto& options = CGameSetup::GetModOptions();
		const auto it = options.find(TRACE);
		world.trace = it != options.end() && it->second == "1";
		Cargo::Init();
	}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		data = {};
		return Data::ParseInto(text, strictness, data);
	}

	uint32_t SaveVersion() const override { return CA::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { CA::SaveState(brain.state, out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		if (version != CA::SAVE_VERSION || SwitchMode() != Mode::On || !CA::LoadState(brain.state, in)) return false;
		loaded = true;
		if (ready) brain.AfterLoad();
		return true;
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "Init", LInit);
		LuaPushRawNamedCFunc(L, "Match", LMatch);
		LuaPushRawNamedCFunc(L, "NeedsMatch", LNeedsMatch);
		LuaPushRawNamedCFunc(L, "GameFrame", LGameFrame);
		LuaPushRawNamedCFunc(L, "UnitFromFactory", LUnitFromFactory);
		LuaPushRawNamedCFunc(L, "UnitIdle", LUnitIdle);
		LuaPushRawNamedCFunc(L, "UnitFinished", LUnitFinished);
		LuaPushRawNamedCFunc(L, "UnitDamaged", LUnitDamaged);
		LuaPushRawNamedCFunc(L, "UnitDestroyed", LUnitDestroyed);
		LuaPushRawNamedCFunc(L, "Take", LTake);
		LuaPushRawNamedCFunc(L, "Teams", LTeams);
		LuaPushRawNamedCFunc(L, "Waves", LWaves);
		LuaPushRawNamedCFunc(L, "Counts", LCounts);
		LuaPushRawNamedCFunc(L, "Paths", LPaths);
	}

	static std::vector<int32_t> Teams() {   // the armies it plays, ascending
		const auto* r = static_cast<AIRule*>(Registry::Get().Find(NAME));
		std::vector<int32_t> out;
		if (r == nullptr || !r->Enabled()) return out;
		for (const auto& [team, t] : r->brain.state.teams) out.push_back(team);
		return out;
	}

private:
	static AIRule* Self(lua_State* L) {
		AIRule* r = static_cast<AIRule*>(Registry::Get().Find(NAME));
		return (r != nullptr && r->Enabled() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
	}

	// a call-in of the gadget: run, then whether events wait
	template<class F> static int CallIn(lua_State* L, F&& run) {
		AIRule* r = Self(L);
		if (r == nullptr || !r->ready) return 0;
		{
			const AIRules::EngineWorld::Entry entry(r->world, L);
			const ScopedTimer timer(hashString(r->TimerName().c_str()));
			run(r->brain);
		}
		lua_pushboolean(L, !r->world.events.empty());
		return 1;
	}

	static int Unit(lua_State* L, int index) { return lua_isnumber(L, index) ? lua_toint(L, index) : CA::NONE; }

	static int LInit(lua_State* L) {
		AIRule* r = Self(L);
		if (r == nullptr) return 0;
		luaL_checktype(L, 1, LUA_TTABLE);
		AIRules::ReadConfig(L, r->data, r->brain.config);
		r->world.ForgetTables();
		const bool running = r->ready || r->loaded;   // a loaded game, or the gadget loaded again: the state stays
		r->ready = true;
		if (running) {
			r->brain.AfterLoad();
			r->loaded = false;
			return 0;
		}
		r->brain.state = {};
		r->brain.MatchGone();
		r->brain.UseConfig();
		lua_getfield(L, 1, "teams");
		if (lua_istable(L, -1)) {
			const int n = static_cast<int>(lua_objlen(L, -1));
			for (int i = 1; i <= n; ++i) {
				lua_rawgeti(L, -1, i);
				r->brain.state.waiting.insert(lua_toint(L, -1));
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
		return 0;
	}

	static int LMatch(lua_State* L) {
		AIRule* r = Self(L);
		if (r == nullptr) return 0;
		luaL_checktype(L, 1, LUA_TTABLE);
		AIRules::ReadMatch(L, 1, r->brain.config);
		r->brain.MatchGiven();
		const std::pair<const char*, AIRules::Table> tables[] = {{"int_state", AIRules::Table::IntelState}, {"silos", AIRules::Table::Silos},
			{"upgrade_tasks", AIRules::Table::UpgradeTasks}, {"dropped", AIRules::Table::Dropped}};
		for (const auto& [key, table] : tables) {
			lua_getfield(L, 1, key);
			r->world.HoldTable(L, table, -1);
			lua_pop(L, 1);
		}
		r->world.starts.clear();
		lua_getfield(L, 1, "start_pos");
		if (lua_istable(L, -1)) {
			lua_pushnil(L);
			while (lua_next(L, -2) != 0) {
				if (lua_istable(L, -1)) {
					lua_rawgeti(L, -1, 1);
					lua_rawgeti(L, -2, 3);   // DESIGN: { x, y, z }
					r->world.starts[lua_toint(L, -4)] = {lua_tofloat(L, -2), lua_tofloat(L, -1)};
					lua_pop(L, 2);
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
		return 0;
	}

	// NeedsMatch(frame): whether Match must be called before this call-in (AiBrain.h)
	static int LNeedsMatch(lua_State* L) {
		AIRule* r = Self(L);
		lua_pushboolean(L, r != nullptr && r->ready && r->brain.NeedsMatch(lua_toboolean(L, 1) != 0));
		return 1;
	}

	static int LGameFrame(lua_State* L) {
		return CallIn(L, [&](CA::Brain& b) { b.GameFrame(luaL_checkint(L, 1)); });
	}
	static int LUnitFromFactory(lua_State* L) {
		return CallIn(L, [&](CA::Brain& b) { b.UnitFromFactory(luaL_checkint(L, 1), luaL_checkint(L, 2)); });
	}
	static int LUnitIdle(lua_State* L) {
		return CallIn(L, [&](CA::Brain& b) { b.UnitIdle(luaL_checkint(L, 1), luaL_checkint(L, 2), luaL_checkint(L, 3)); });
	}
	static int LUnitFinished(lua_State* L) {
		return CallIn(L, [&](CA::Brain& b) { b.UnitFinished(luaL_checkint(L, 1), luaL_checkint(L, 2), luaL_checkint(L, 3)); });
	}
	static int LUnitDamaged(lua_State* L) {
		return CallIn(L, [&](CA::Brain& b) {
			b.UnitDamaged(luaL_checkint(L, 1), luaL_checkint(L, 2), luaL_checkint(L, 3), Unit(L, 4), Unit(L, 5), Unit(L, 6));   // DESIGN: the call-in's arguments
		});
	}
	static int LUnitDestroyed(lua_State* L) {
		return CallIn(L, [&](CA::Brain& b) { b.UnitDestroyed(luaL_checkint(L, 1), luaL_checkint(L, 2)); });
	}

	static void Put(lua_State* L, const char* key, float v) {
		lua_pushnumber(L, v);
		lua_setfield(L, -2, key);
	}
	static void Put(lua_State* L, const char* key, int v) { Put(L, key, static_cast<float>(v)); }
	static void PutFlag(lua_State* L, const char* key, bool v) {
		lua_pushboolean(L, v);
		lua_setfield(L, -2, key);
	}
	static void PutText(lua_State* L, const char* key, const std::string& v) {
		lua_pushstring(L, v.c_str());
		lua_setfield(L, -2, key);
	}

	static int LTake(lua_State* L) {
		AIRule* r = Self(L);
		if (r == nullptr) return 0;
		std::vector<CA::Event> events;
		events.swap(r->world.events);
		lua_createtable(L, static_cast<int>(events.size()), 0);
		int at = 0;
		for (const CA::Event& e : events) {
			lua_newtable(L);
			for (const CA::Field& f : e.fields) {
				if (f.type == CA::Field::Type::Number) Put(L, f.key.c_str(), f.number);
				else if (f.type == CA::Field::Type::Bool) PutFlag(L, f.key.c_str(), f.flag);
				else PutText(L, f.key.c_str(), f.text);
			}
			PutText(L, "kind", e.kind);
			Put(L, "team", e.team);
			Put(L, "frame", e.frame);
			lua_rawseti(L, -2, ++at);
		}
		return 1;
	}

	static int LTeams(lua_State* L) {
		AIRule* r = Self(L);
		if (r == nullptr) return 0;
		lua_newtable(L);
		for (const auto& [team, t] : r->brain.state.teams) {
			lua_newtable(L);
			Put(L, "team", team);
			PutText(L, "setting", t.setting);
			Put(L, "sx", t.sx);
			Put(L, "sz", t.sz);
			Put(L, "ex", t.ex);
			Put(L, "ez", t.ez);
			PutFlag(L, "waterLine", t.waterLine);
			PutText(L, "mapKind", t.mapKind);
			if (t.hasWater) {
				lua_newtable(L);
				lua_pushnumber(L, t.water.x);
				lua_rawseti(L, -2, 1);
				lua_pushnumber(L, t.water.z);
				lua_rawseti(L, -2, 2);
				lua_setfield(L, -2, "water");
			}
			lua_rawseti(L, -2, team);
		}
		return 1;
	}

	static int LWaves(lua_State* L) {
		AIRule* r = Self(L);
		if (r == nullptr) return 0;
		lua_newtable(L);
		const auto t = r->brain.state.teams.find(luaL_checkint(L, 1));
		if (t == r->brain.state.teams.end()) return 1;
		int at = 0;
		for (const CA::Wave& w : t->second.waves) {
			lua_newtable(L);
			Put(L, "id", w.id);
			PutText(L, "phase", CA::PhaseName(w.phase));
			lua_newtable(L);
			int n = 0;
			for (const int u : w.units) {
				lua_pushnumber(L, u);
				lua_rawseti(L, -2, ++n);
			}
			lua_setfield(L, -2, "units");
			lua_rawseti(L, -2, ++at);
		}
		return 1;
	}

	static int LCounts(lua_State* L) {
		AIRule* r = Self(L);
		if (r == nullptr) return 0;
		const AIRules::EngineWorld::Entry entry(r->world, L);
		const CA::Counts c = r->brain.Count(luaL_checkint(L, 1));
		lua_newtable(L);
		constexpr CA::Kind ALWAYS[] = {CA::Kind::Engineer, CA::Kind::Land, CA::Kind::Arty, CA::Kind::Air, CA::Kind::Scout, CA::Kind::Naval,
			CA::Kind::FacLand, CA::Kind::FacAir, CA::Kind::FacNav, CA::Kind::Mex, CA::Kind::Gen};   // the Lua's zeroes; others absent at 0
		for (const CA::Kind k : ALWAYS) Put(L, CA::KindName(k), 0);
		for (size_t k = 1; k < CA::KINDS; ++k)
			if (c.n[k] != 0) Put(L, CA::KindName(static_cast<CA::Kind>(k)), c.n[k]);
		Put(L, "fac", c.fac);
		if (c.eng2 != 0) Put(L, "eng2", c.eng2);
		if (c.land2 != 0) Put(L, "land2", c.land2);
		PutFlag(L, "building_fac", c.buildingFac);
		PutFlag(L, "upgrading", c.upgrading);
		return 1;
	}

	static int LPaths(lua_State* L) {
		AIRule* r = Self(L);
		if (r == nullptr) return 0;
		const CA::Paths& p = r->brain.state.paths;
		lua_newtable(L);
		Put(L, "frame", p.frame);
		Put(L, "used", p.used);
		Put(L, "size", p.size);
		Put(L, "queries", p.queries);
		Put(L, "hits", p.hits);
		Put(L, "pending", p.pending);
		return 1;
	}

	AIRules::EngineWorld world;
	CA::Brain brain{world};
	AIRules::ConfigData data;   // data/kt1/ai.json
	bool loaded = false;   // Load ran and Init did not yet
	bool ready = false;    // Init ran
};

} // namespace

std::vector<int32_t> AiApi::Teams() { return AIRule::Teams(); }

KT1_REGISTER_SYSTEM(AI, 4750, AIRule)

} // namespace KT1
