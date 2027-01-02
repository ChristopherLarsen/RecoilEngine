/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: AI (version 2). The computer opponent (REQ AI-001 to AI-019).
//
// Replaces:   LuaRules/Gadgets/ai_kardashev.lua (an H07 pass keeps its place: "Kardashev AI", layer 10), gamedata/ai_jobs.lua, ai_classes.lua
//             and ai_roles.lua
// Switch:     mod option kt1_ai = 0 / 1; on where the archive has gamedata/kt1/defaults/ai-v1.txt. No check mode: it feeds
//             back into what it reads. It needs Economy, IntelMemory and Placement on and plays nothing without
// Config:     data/kt1/ai.json (roles, base mix, counters: AiConfigData.h) and the game's AI tables and options (AiConfig.h), read at the
//             first call-in of a match or of a loaded game, so a load needs no Lua
// State:      Core/AI/AiState.h
// Saved game: Persist::Saved, Core/AI/AiSave.cpp
// Writes:     orders (as Spring.GiveOrderToUnit), the economy's extra production (Economy API), log lines
// Trace:      mod option kt1_ai_trace = 1: every order, event and random draw, "[AITRACE] ..."; ai_log = 1: its events, "[AI] ..."
// Lua (synced handles only), for the development gadgets (dev_mch_views.lua):
//   Take() -> the events since, oldest first        Teams() -> { [team] = { sx, sz, ... } }
//   Waves(team) -> { { id, units }, ... }    Counts(team)    Paths() -> { frame, used, size, queries, hits, pending }
// Determinism: unit tables in ascending unit id, lists in the engine's own order (the Lua's); the synced random draws of the
//             Lua, in its order.
// Doc:        game-build docs/engine/rules/ai.md

#include <algorithm>
#include <set>
#include <string>

#include "AiApi.h"
#include "AiConfig.h"
#include "AiWorld.h"

#include "ExternalAI/SkirmishAIHandler.h"
#include "Game/KT1/Core/AI/AiBrain.h"
#include "Game/KT1/Core/AI/AiCodes.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Host/MockPlayers.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Cargo/CargoApi.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "Game/KT1/Rules/Intel/IntelDetectApi.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Game/KT1/Core/AI/AiPicks.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/TeamHandler.h"
#include "System/Log/ILog.h"
#include "System/TimeProfiler.h"

namespace KT1 {
namespace {

namespace CA = Core::AI;
constexpr const char* NAME = "AI";
constexpr int VERSION = 2;                     // DESIGN: the rule version
constexpr const char* TRACE = "kt1_ai_trace";
constexpr const char* PASS = "Kardashev AI";
constexpr double LAYER = 10;                   // KT1 lint: allow double,number-label the gadget's layer
constexpr size_t EVENTS = 4096;                // DESIGN: the events kept for the development gadgets
enum Arg { A0 = 0, A1, A2, A3, A4, A5, A6, A7 };   // DESIGN: a call-in's arguments

class AIRule : public Rule {
public:
	AIRule() : Rule({NAME, VERSION, true, "LuaRules/Gadgets/ai_kardashev.lua", false, false, false, Core::Registry::Persist::Saved}) {}

	void Start() override {
		brain.state = {};
		brain.MatchGone();
		loaded = false;
		ready = false;
		playing = false;
		world.events.clear();
		kept.clear();
		world.trace = MatchFacts::Option(TRACE) == "1";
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
		ready = false;
		playing = Replacing() || !brain.state.waiting.empty() || !brain.state.teams.empty();
		return true;
	}
	void LuaPasses(std::vector<LuaPass>& out) const override {
		if (!Armies().empty() || Replacing())
			out.push_back({PASS, LAYER, {"Initialize", "GameFrame", "UnitFromFactory", "UnitIdle", "UnitFinished", "UnitDamaged", "UnitDestroyed", "UnitGiven"}});
	}
	void RunPass(const std::string&, int f) override {
		Run(true, [f](CA::Brain& b) { b.GameFrame(f); });
	}
	int PassCallIn(const std::string&, const std::string& callin, lua_State* L, int first) override {
		const auto I = [L, first](int i) { return luaL_checkint(L, first + i); };
		const auto Or = [L, first](int i) { return lua_isnumber(L, first + i) ? lua_toint(L, first + i) : CA::NONE; };
		if (callin == "Initialize") Begin();
		else if (callin == "UnitFromFactory") Run(false, [&](CA::Brain& b) { b.UnitFromFactory(I(A3), I(A2)); });
		else if (callin == "UnitIdle") Run(false, [&](CA::Brain& b) { b.UnitIdle(I(A0), I(A1), I(A2)); });
		else if (callin == "UnitFinished") Run(false, [&](CA::Brain& b) {
			b.UnitFinished(I(A0), I(A1), I(A2));
			if (b.state.started && b.config.DefAt(I(A1)).kind == CA::Kind::Cu) Omni();
		});
		else if (callin == "UnitDamaged") Run(false, [&](CA::Brain& b) { b.UnitDamaged(I(A0), I(A1), I(A2), Or(A7), Or(A7 + 1), Or(A7 + 2)); });   // DESIGN: attacker, its def and team
		else if (callin == "UnitDestroyed") Run(false, [&](CA::Brain& b) {
			b.UnitDestroyed(I(A0), I(A2));
			if (b.state.started && b.config.DefAt(I(A1)).kind == CA::Kind::Cu) Omni(I(A0));
		});
		else Run(false, [&](CA::Brain& b) {
			b.UnitGiven(I(A0), I(A1), I(A2), I(A3));
			if (b.state.started && b.config.DefAt(I(A1)).kind == CA::Kind::Cu) Omni();
		});
		return 0;
	}

	bool PassHit(const std::string&, const Blow& h) override {
		const auto Or = [&h](int v) { return h.attacker != NONE_THERE ? v : CA::NONE; };
		Run(false, [&](CA::Brain& b) { b.UnitDamaged(h.unit, h.def, h.team, Or(h.attacker), Or(h.attackerDef), Or(h.attackerTeam)); });
		return true;
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "Take", LTake);
		LuaPushRawNamedCFunc(L, "Teams", LTeams);
		LuaPushRawNamedCFunc(L, "Waves", LWaves);
		LuaPushRawNamedCFunc(L, "Counts", LCounts);
		LuaPushRawNamedCFunc(L, "Paths", LPaths);
		LuaPushRawNamedCFunc(L, "PickJob", LPickJob);
	}

	static void EnhancementRates(int32_t team, int32_t def, float& rate, float& mass, float& energy) {
		const auto* r = static_cast<AIRule*>(Registry::Get().Find(NAME));
		if (r && r->Enabled() && r->playing && r->ready)
			r->brain.EnhancementRates(team, def, rate, mass, energy);
	}

	static bool Takeover(int32_t team) {
		auto* r = static_cast<AIRule*>(Registry::Get().Find(NAME));
		if (r == nullptr || !r->Enabled() || !Replacing() || !r->playing) return false;
		if (r->brain.state.waiting.count(team) == 0 && r->brain.state.teams.count(team) == 0)
			r->Run(false, [r, team](CA::Brain& b) { b.Adopt(team); r->Omni(); });
		return r->playing;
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

	static bool Replacing() {   // AI-008: the lobby's choice that it takes over armies whose players left
		const auto v = MatchFacts::Given("ai_replacement");
		return v == "1" || v == "true";
	}
	// the armies this opponent plays, ascending: by its name, or, for demos and the stress harness, by mod option
	static std::vector<int> Armies() {
		const std::vector<int> asked = CA::OptionNumbers(MatchFacts::Option("ai_teams"));
		std::vector<int> out;
		for (int t = 0; t < teamHandler.ActiveTeams(); ++t)
			if (Named(t) || MockPlayers::Plays(t) || std::find(asked.begin(), asked.end(), t) != asked.end()) out.push_back(t);
		return out;
	}
	static bool Named(int team) {   // Spring.GetTeamLuaAI
		for (const uint8_t id : skirmishAIHandler.GetSkirmishAIsInTeam(team)) {
			const SkirmishAIData* ai = skirmishAIHandler.GetSkirmishAI(id);
			if (ai->isLuaAI) return ai->shortName == "KardashevAI" || ai->shortName == "SplinterAI";   // the second: start scripts of the earlier name
		}
		return false;
	}
	static bool Able() {
		for (const char* name : {NAME, "Economy", "IntelMemory", "Placement"}) {
			const Rule* r = Registry::Get().Find(name);
			if (r != nullptr && r->SwitchMode() == Mode::On) continue;
			LOG_L(L_ERROR, "[AI] the computer opponent needs the engine's %s on: it does not play this match", name);
			return false;
		}
		return true;
	}
	void Begin() {
		if (loaded) return;
		brain.state = {};
		brain.MatchGone();
		const std::vector<int> armies = Armies();
		playing = (!armies.empty() || Replacing()) && Able();
		if (!playing) return;
		AIRules::ReadConfig(data, brain.config);
		ready = true;
		brain.UseConfig();
		brain.state.waiting.insert(armies.begin(), armies.end());
	}
	void Omni(int removed = CA::NONE) {
		if (brain.config.cheats.empty() || !brain.config.lobby.omni) return;
		const auto allies = brain.OmniAllies(removed);
		for (const auto& [ally, active] : allies) IntelDetectApi::GlobalOmni(ally, active);   // PARITY:MR7 CheatBuffs.lua:51-67: omni too, so cloak hides nothing
		const auto fog = MatchFacts::Given("fog");
		if (fog && *fog != "1" && *fog != "true") return;   // MatchOptions grants sight independently
		for (const auto& [ally, active] : allies)
			if (losHandler->GetGlobalLOS(ally) != active) losHandler->SetGlobalLOS(ally, active);
	}
	// the tables are not in a save: read again, then the match's own data before a call-in that needs them
	template<class F> void Run(bool frame, F&& run) {
		if (!playing) return;
		const ScopedTimer timer(hashString(TimerName().c_str()));
		if (!ready) {
			if (!(playing = Able())) return;
			AIRules::ReadConfig(data, brain.config);
			ready = true;
			brain.MatchGone();
			brain.AfterLoad();
			loaded = false;
		}
		if (brain.NeedsMatch(frame)) {
			AIRules::ReadMatch(brain.config);
			Omni();
			brain.MatchGiven();
		}
		run(brain);
		if (!world.events.empty()) Keep();
	}
	void Keep() {
		for (CA::Event& e : world.events) {
			if (brain.config.log) LOG("%s", CA::LogText(e).c_str());
			kept.push_back(std::move(e));
		}
		world.events.clear();
		if (kept.size() > 2 * EVENTS) kept.erase(kept.begin(), kept.end() - static_cast<std::ptrdiff_t>(EVENTS));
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
		events.swap(r->kept);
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

	// AI-015 E to K: the factory picker (Core/AI/AiPicks) on inputs a test builds. (factory def name, context) -> job, unit def
	// name, tied; context: { setting =, have = { [class] = n }, effMass =, effEnergy =, landThreat =, airThreat =, ownAaThreat =,
	// enemyAirCount = }; values (optional): { assault, artillery, artilleryRatio, antiAir, antiAirRatio, armyCap, responseAntiAir }
	// over the game's job values. The draw is the synced generator's.
	static float Field(lua_State* L, int t, const char* k, float otherwise) {
		lua_getfield(L, t, k);
		const float v = lua_isnumber(L, -1) ? lua_tofloat(L, -1) : otherwise;
		lua_pop(L, 1);
		return v;
	}
	static int LPickJob(lua_State* L) {
		AIRule* r = Self(L);
		if (r == nullptr) return 0;
		const CA::Config& config = r->brain.config;
		const std::string facName = luaL_checkstring(L, 1);
		luaL_checktype(L, 2, LUA_TTABLE);
		int factory = CA::NONE;
		for (size_t id = 0; id < config.defs.size(); ++id)
			if (config.defs[id].name == facName) { factory = static_cast<int>(id); break; }
		if (factory == CA::NONE) return luaL_error(L, "PickJob: no def %s", facName.c_str());
		std::vector<CA::Offer> offered;
		for (const int id : config.DefAt(factory).options) {   // as Brain::PickByJob
			const CA::Def& d = config.DefAt(id);
			if (!d.classed || !(d.domain == "land" || d.domain == "air" || d.domain == "naval") || !d.canMove || d.testOnly) continue;
			if (d.cls == "scout" || d.cls == "engineer" || d.cls == "transport" || d.cls == "commander" || d.cls == "factory") continue;
			offered.push_back({id, d.cls, static_cast<int>(d.clsTier), d.domain, d.ident});
		}
		CA::JobContext c;
		lua_getfield(L, 2, "setting");
		const std::string setting = lua_isstring(L, -1) ? lua_tostring(L, -1) : "";
		lua_pop(L, 1);
		c.groups = &config.jobs.Groups(setting);
		std::set<std::string> given;                            // groups = { "land base", ... }: a test's setting (R12)
		lua_getfield(L, 2, "groups");
		if (lua_istable(L, -1)) {
			for (int i = 1;; ++i) {
				lua_rawgeti(L, -1, i);
				if (!lua_isstring(L, -1)) { lua_pop(L, 1); break; }
				given.insert(lua_tostring(L, -1));
				lua_pop(L, 1);
			}
			c.groups = &given;
		}
		lua_pop(L, 1);
		lua_getfield(L, 2, "have");
		if (lua_istable(L, -1)) {
			for (lua_pushnil(L); lua_next(L, -2) != 0; lua_pop(L, 1))
				if (lua_israwstring(L, -2) && lua_isnumber(L, -1)) { c.have[lua_tostring(L, -2)] = lua_toint(L, -1); c.haveTier[{lua_tostring(L, -2), 1}] = lua_toint(L, -1); }   // tier 1
		}
		lua_pop(L, 1);
		c.effMass = Field(L, 2, "effMass", c.effMass);
		c.effEnergy = Field(L, 2, "effEnergy", c.effEnergy);
		c.landThreat = Field(L, 2, "landThreat", 0);
		c.airThreat = Field(L, 2, "airThreat", 0);
		c.ownAaThreat = Field(L, 2, "ownAaThreat", 0);
		c.enemyAirCount = static_cast<int>(Field(L, 2, "enemyAirCount", 0));
		c.cost = [&config](int id) { return config.DefAt(id).metalCost; };
		CA::JobValues jobs = config.jobs;                       // a test's job values over the game's (SF-AI-15b): optional third table
		if (lua_istable(L, 3)) {
			jobs.land1.assault = Field(L, 3, "assault", jobs.land1.assault);
			jobs.land1.artillery = Field(L, 3, "artillery", jobs.land1.artillery);
			jobs.land1.artilleryRatio = Field(L, 3, "artilleryRatio", jobs.land1.artilleryRatio);
			jobs.land1.antiAir = Field(L, 3, "antiAir", jobs.land1.antiAir);
			jobs.land1.antiAirRatio = Field(L, 3, "antiAirRatio", jobs.land1.antiAirRatio);
			jobs.land1.armyCap = Field(L, 3, "armyCap", jobs.land1.armyCap);
			jobs.response.antiAir = Field(L, 3, "responseAntiAir", jobs.response.antiAir);
		}
		const CA::JobPick pick = CA::PickJob(jobs, offered, c, [](int n) { return n <= 1 ? 1 : 1 + static_cast<int>(gsRNG.NextInt(n)); });
		lua_pushstring(L, pick.name.c_str());
		lua_pushstring(L, pick.id != CA::NONE ? config.DefAt(pick.id).name.c_str() : "");
		lua_pushnumber(L, pick.tied);
		return 3;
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
	std::vector<CA::Event> kept;   // for the development gadgets; not match state
	bool loaded = false;    // Load ran and no call-in did yet
	bool ready = false;     // the config is read
	bool playing = false;   // an army is its own, and the rules it needs are on
};

} // namespace

void AiApi::EnhancementRates(int32_t team, int32_t def, float& rate, float& mass, float& energy) {
	AIRule::EnhancementRates(team, def, rate, mass, energy);
}
std::vector<int32_t> AiApi::Teams() { return AIRule::Teams(); }
bool AiApi::Takeover(int32_t team) { return AIRule::Takeover(team); }

KT1_REGISTER_SYSTEM(AI, 4750, AIRule)

} // namespace KT1
