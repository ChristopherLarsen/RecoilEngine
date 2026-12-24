/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: MatchStats (version 1; LUA-FREE S27). Per army and unit class: units built, lost and killed, and the command units' deaths.
//
// Replaces:   LuaRules/Gadgets/stats_recorder.lua
// Switch:     mod option kt1_matchstats
// Config:     none: classes from the unit defs
// Timer:      KT1::MatchStats
// Place:      an H07 pass at the gadget's layer (300) with its call-ins
// Synced:     yes (it writes public rules params only); saved (Persist::Saved)
//   team  <t>:  st_built_<class>, st_lost_<class>, st_kills_<class>, st_show_score
//   game:       st_cmdkills = N, st_cmdkill_<i> = "<step>,<victim army>,<killer army or -1>"
//
// Differences from the Lua: the zeros are written at the first step; the counts survive a load.
// KT1 lint: allow direct-write public rules params; the rule has no check mode

#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <string>
#include <vector>

#include "Game/KT1/Core/Damage/BlastState.h"
#include "Game/KT1/Core/MatchStats/StatsState.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Core/VisionPoints/VisionPoints.h"
#include "Game/KT1/Host/SimHooks.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/CargoDeath/CargoKiller.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Damage/DamageApi.h"
#include "Game/KT1/Rules/MatchStats/MatchStatsApi.h"
#include "Game/KT1/Rules/Relations/RelationsApi.h"
#include "Game/KT1/Rules/UnitCap/UnitCapWorld.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaRulesParams.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Misc/TeamStatistics.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"

namespace KT1 {

namespace NS = Core::MatchStats;

namespace {

constexpr const char* NAME = "MatchStats";
constexpr const char* PASS = "Statistics recorder";   // the gadget's own name: its place in its layer
constexpr double LAYER = 300;                         // KT1 lint: allow double,number-label the gadget's layer

class MatchStats;
const MatchStats* live = nullptr;   // 18-027: the running recorder, for the score screen's lines

class MatchStats : public Rule {
public:
	~MatchStats() override {
		if (live == this) live = nullptr;
	}
	const NS::State& Counts() const { return state; }
	MatchStats() : Rule({NAME, 1, true, "LuaRules/Gadgets/stats_recorder.lua", false, false, true, Core::Registry::Persist::Saved}) {}

	void Start() override {
		live = this;
		SimHooks::AddUnitDamaged(NAME, 0, [](const CUnit* victim, const CUnit* by, float amount, int, int, bool paralyzer) {
			if (paralyzer || !(amount > 0) || !std::isfinite(amount)) return;
			static const std::string taken = "kt1_stat_DamageTaken", dealt = "kt1_stat_DamageDealt";
			if (victim && live && live->ClassOf(*victim) == NS::Commander) {
				if (CUnit* u = Doors::Unit(victim->id))
					Doors::Param(*u, RelationsApi::LAST_DAMAGE, static_cast<float>(gs->GetLuaSimFrame()));
			}
			AddDamage(victim, taken, amount);
			AddDamage(by, dealt, amount);
		});
		classOf.assign(static_cast<size_t>(unitDefHandler->NumUnitDefs()) + 1, NS::Land);
		classesOf.assign(classOf.size(), 1u << NS::Land);
		for (int id = 1; id <= static_cast<int>(unitDefHandler->NumUnitDefs()); ++id) {
			const UnitDef* ud = unitDefHandler->GetUnitDefByID(id);
			if (ud != nullptr) classOf[static_cast<size_t>(id)] = NS::ClassOf(Facts(*ud)), classesOf[static_cast<size_t>(id)] = NS::ClassesOf(Facts(*ud));
		}
	}
	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "GetUnitStat", LUnitGet);
		LuaPushRawNamedCFunc(L, "SetUnitStat", LUnitSet);
		LuaPushRawNamedCFunc(L, "GetArmyStat", LTree);
		LuaPushRawNamedCFunc(L, "GetArmyStatValue", LGet);
		LuaPushRawNamedCFunc(L, "GetBlueprintStat", LGet);
		LuaPushRawNamedCFunc(L, "SetArmyStat", LSet);
		LuaPushRawNamedCFunc(L, "SetArmyShowScore", LShowScore);
	}
	void LuaPasses(std::vector<LuaPass>& out) const override { out.push_back({PASS, LAYER, {"GameFrame", "UnitFinished", "UnitDestroyed"}}); }
	void RunPass(const std::string&, int frame) override {
		constexpr int PERIOD = TeamStatistics::statsPeriod * GAME_SPEED;   // DESIGN: with the engine's statistics history
		if (state.begun) {
			if (frame % PERIOD == 0) Sample(frame);
			return;
		}
		state.begun = true;
		Sample(frame);
		for (int32_t t = 0; t < teamHandler.ActiveTeams(); ++t) {
			if (t == teamHandler.GaiaTeamID()) continue;
			for (int32_t c = 0; c < NS::CLASSES; ++c)
				for (int32_t k = 0; k < NS::KINDS; ++k) {
					const auto it = state.counts.find(NS::State::Key(t, static_cast<NS::Kind>(k), static_cast<NS::Class>(c)));
					Show(t, static_cast<NS::Kind>(k), static_cast<NS::Class>(c), it != state.counts.end() ? it->second : 0);
				}
		}
		Doors::GameParam("st_cmdkills", static_cast<float>(state.commandDeaths), Doors::PUBLIC);
	}
	int PassCallIn(const std::string&, const std::string& callin, lua_State* L, int first) override {
		const CUnit* u = Doors::Unit(luaL_checkint(L, first));
		if (u == nullptr || u->unitDef == nullptr || u->unitDef->name == Core::VisionPoints::MARKER) return 0;
		if (callin == "UnitFinished") {
			if (u->team != teamHandler.GaiaTeamID()) Bump(u->team, NS::Built, *u);
		} else if (callin == "UnitDestroyed") {
			constexpr int ATTACKER_TEAM = 5;   // DESIGN: the call-in's sixth argument
			Destroyed(*u, lua_isnumber(L, first + ATTACKER_TEAM) ? lua_toint(L, first + ATTACKER_TEAM) : Doors::NO_UNIT);
		}
		return 0;
	}
	uint32_t SaveVersion() const override { return NS::SAVE_VERSION; }
	uint32_t MinLoadVersion() const override { return 1; }   // DESIGN: counts-only saves are still readable
	void Save(Core::Registry::Writer& w) const override {
		NS::State copy = state;
		Core::Registry::WalkOut a(w);
		a(copy);
	}
	bool Load(Core::Registry::Reader& r, uint32_t version) override {
		Core::Registry::WalkIn a(r);
		return state.Read(a, version);
	}

private:
	// Synced scenario scripts only. Do not disclose hidden army data to unsynced callers.
	// Unit-owned values live through save/load and transfer, and disappear before
	// the id can be reused. Lifecycle already maintains the HUD's kill count.
	static void AddDamage(const CUnit* unit, const std::string& key, float amount) {
		if (unit == nullptr) return;
		auto* u = Doors::Unit(unit->id);
		if (u == nullptr) return;
		auto& p = u->modParams[key];
		const auto* prev = std::get_if<float>(&p.value);
		const float next = (prev ? *prev : 0) + amount;
		if (std::isfinite(next)) p.value = next;
	}
	static int UnitStat(lua_State* L, bool set) {
		if (!live || !CLuaHandle::GetHandleSynced(L)) return 0;
		auto* u = Doors::Unit(luaL_checkint(L, 1));
		const std::string name = luaL_checkstring(L, 2);
		if (!u || name.empty()) return 0;
		const bool kills = name == "kills" || name == "Kills";
		const std::string key = kills ? "kills" : "kt1_stat_" + name;
		auto it = u->modParams.find(key);
		if (set || (it == u->modParams.end() && !lua_isnoneornil(L, 3))) {
			const int los = LuaRulesParams::RULESPARAMLOS_PRIVATE | (kills ? LuaRulesParams::RULESPARAMLOS_INLOS : 0);
			if (lua_type(L, 3) == LUA_TNUMBER) {
				const float n = static_cast<float>(lua_tonumber(L, 3));
				if (!std::isfinite(n)) return 0;
				Doors::Param(*u, key.c_str(), n, los);
			} else if (!kills && lua_type(L, 3) == LUA_TSTRING) {
				Doors::Param(*u, key.c_str(), std::string(lua_tostring(L, 3)), los);
			}
			if (set) return 0;
			it = u->modParams.find(key);
		}
		if (it == u->modParams.end()) { lua_pushnil(L); return 1; }
		const auto& v = it->second.value;
		lua_createtable(L, 0, 3);
		lua_pushsstring(L, name); lua_setfield(L, -2, "Name");
		if (const auto* text = std::get_if<std::string>(&v)) {
			lua_pushliteral(L, "String"); lua_setfield(L, -2, "Type");
			lua_pushsstring(L, *text);
		} else if (const auto* n = std::get_if<float>(&v)) {
			lua_pushstring(L, std::trunc(*n) == *n ? "Integer" : "Float"); lua_setfield(L, -2, "Type");
			lua_pushnumber(L, *n);
		} else return 0;
		lua_setfield(L, -2, "Value");
		return 1;
	}
	static int LUnitGet(lua_State* L) { return UnitStat(L, false); }
	static int LUnitSet(lua_State* L) { return UnitStat(L, true); }
	static MatchStats* Recorder(lua_State* L) {
		if (!CLuaHandle::GetHandleSynced(L) || !teamHandler.IsValidTeam(luaL_checkint(L, 1))) return nullptr;
		auto* r = static_cast<MatchStats*>(Registry::Get().Find(NAME));
		return r && r->Enabled() ? r : nullptr;
	}
	static void PushTree(lua_State* L, const NS::StatNode& node) {
		luaL_checkstack(L, 5, __func__);
		lua_createtable(L, 0, 5);
		lua_pushsstring(L, node.name); lua_setfield(L, -2, "Name");
		if (const auto* row = node.row) {
			lua_pushstring(L, row->integer ? "Integer" : "Float"); lua_setfield(L, -2, "Type");
			if (row->integer) lua_pushinteger(L, *row->integer);
			else lua_pushnumber(L, row->value);
			lua_setfield(L, -2, "Value");
			if (!row->blueprints.empty()) {
				lua_createtable(L, 0, static_cast<int>(row->blueprints.size()));
				for (const auto& [id, value] : row->blueprints) {
					const UnitDef* def = unitDefHandler->GetUnitDefByID(id);
					if (!def) continue;
					char formatted[64];
					std::snprintf(formatted, sizeof(formatted), "%.2f", value);
					lua_pushstring(L, formatted);
					lua_setfield(L, -2, def->name.c_str());
				}
				lua_setfield(L, -2, "Blueprints");
			}
		}
		if (!node.children.empty()) {
			lua_createtable(L, static_cast<int>(node.children.size()), 0);
			int index = 0;
			for (const auto& child : node.children) {
				PushTree(L, child);
				lua_rawseti(L, -2, ++index);
			}
			lua_setfield(L, -2, "Children");
		}
	}
	static void SetTotal(NS::Stat& row, lua_Number n) {
		if (n >= -2147483648.0f && n < 2147483648.0f && std::trunc(n) == n)
			row.SetInteger(static_cast<int32_t>(n));
		else row.Set(0, static_cast<float>(n));
	}
	static int LTree(lua_State* L) {
		auto* r = Recorder(L);
		if (!r) return 0;
		const int team = lua_toint(L, 1);
		const std::string key = luaL_checkstring(L, 2);
		auto tree = r->state.Tree(team, key);
		if (!tree.row && tree.children.empty() && !key.empty() && lua_isnumber(L, 3)) {
			const auto n = lua_tonumber(L, 3);
			if (!std::isfinite(static_cast<float>(n))) return 0;
			SetTotal(r->state.Named(team, key), n);
			tree = r->state.Tree(team, key);
		}
		PushTree(L, tree);
		return 1;
	}
	bool Category(int id, const std::string& filter) const {
		const UnitDef* ud = unitDefHandler->GetUnitDefByID(id);
		if (!ud || id <= 0 || static_cast<size_t>(id) >= classOf.size()) return false;
		if (NS::HasTag("ALLUNITS", filter) || NS::HasTag(ud->categoryString, filter)
			|| NS::HasTag(NS::CLASS_NAMES[classOf[id]], filter)) return true;
		const auto tags = ud->customParams.find("target_classes");
		return tags != ud->customParams.end() && NS::HasTag(tags->second.c_str(), filter);
	}
	static int LGet(lua_State* L) {
		auto* r = Recorder(L);
		if (!r) return 0;
		const auto* row = r->state.Find(lua_toint(L, 1), luaL_checkstring(L, 2));
		if (!row) { lua_pushnumber(L, 0); return 1; }
		if (lua_type(L, 3) == LUA_TSTRING) {
			const std::string category = lua_tostring(L, 3);
			lua_pushnumber(L, row->Sum([&](int id) { return r->Category(id, category); }));
			return 1;
		}
		const int def = luaL_optint(L, 3, 0);
		if (def < 0 || def > static_cast<int>(unitDefHandler->NumUnitDefs())) return 0;
		if (def == 0 && row->integer) lua_pushinteger(L, *row->integer);
		else lua_pushnumber(L, row->Get(def));
		return 1;
	}
	static int LSet(lua_State* L) {
		auto* r = Recorder(L);
		if (!r) return 0;
		const int def = luaL_optint(L, 4, 0);
		const float n = static_cast<float>(luaL_checknumber(L, 3));
		const std::string key = luaL_checkstring(L, 2);
		if (key.empty() || !std::isfinite(n) || def < 0 || def > static_cast<int>(unitDefHandler->NumUnitDefs())) return 0;
		auto& row = r->state.Named(lua_toint(L, 1), key);
		if (def == 0) SetTotal(row, lua_tonumber(L, 3));
		else row.Set(def, n);
		return 0;
	}
	static int LShowScore(lua_State* L) {
		if (Recorder(L)) Doors::TeamParam(lua_toint(L, 1), "st_show_score", lua_toboolean(L, 2) ? 1.0f : 0.0f, Doors::PUBLIC);
		return 0;
	}
	static NS::DefFacts Facts(const UnitDef& ud) {
		const auto value = [&ud](const char* key) {
			const auto it = ud.customParams.find(key);
			return it != ud.customParams.end() ? std::string(it->second.c_str()) : std::string();
		};
		const auto number = [](const std::string& s, float none) {
			char* end = nullptr;
			const float v = std::strtof(s.c_str(), &end);
			return end != s.c_str() && *end == '\0' ? v : none;
		};
		NS::DefFacts f;
		f.commandUnit = value("command_unit") == "1";
		const bool own = ud.customParams.find("tier") != ud.customParams.end();
		f.tier = number(own ? value("tier") : value("eco_tier"), 1);
		f.canFly = ud.canfly;
		f.speed = ud.speed;
		f.minWaterDepth = ud.minWaterDepth;
		return f;
	}
	NS::Class ClassOf(const CUnit& u) const { return classOf[static_cast<size_t>(u.unitDef->id)]; }
	static void Show(int32_t team, NS::Kind k, NS::Class c, int32_t n) {
		const std::string key = std::string("st_") + NS::KIND_NAMES[static_cast<size_t>(k)] + "_" + NS::CLASS_NAMES[static_cast<size_t>(c)];
		Doors::TeamParam(team, key.c_str(), static_cast<float>(n), Doors::PUBLIC);
	}
	void Sample(int frame) {
		for (int32_t t = 0; t < teamHandler.ActiveTeams(); ++t) {
			if (t == teamHandler.GaiaTeamID()) continue;
			if (UnitCapWorld::ScoreClosed(t)) continue;   // PARITY:MR3
			state.Sample(t, frame);
			// Snapshot the same cumulative, progress-scaled values as the live score.
			const auto value = [t](const char* key) { return UnitCapWorld::ScoreValue(t, key); };
			state.fighting[t][frame] = {value("mch_score_md"), value("mch_score_ml"),
				value("mch_score_ed"), value("mch_score_el"), value("mch_score_kills")};
		}
	}
	void Bump(int32_t team, NS::Kind k, const CUnit& u) {   // audit-score-stats: in every class of the unit
		state.BumpAll(team, k, classesOf[static_cast<size_t>(u.unitDef->id)], u.unitDef->id, [team, k](NS::Class c, int32_t n) {
			if (!UnitCapWorld::ScoreClosed(team)) Show(team, k, c, n);   // PARITY:MR3 the shown count stands still, the statistics go on
		});
	}

	void Destroyed(const CUnit& u, int32_t attackerTeam) {
		const int32_t gaia = teamHandler.GaiaTeamID(), team = u.team;
		if (team == gaia) return;
		const bool direct = attackerTeam >= 0;
		attackerTeam = MatchStatsApi::KillerOf(u, attackerTeam);
		if (u.buildProgress < 1) return;                   // never counted as built
		const NS::Class c = ClassOf(u);
		if (u.countsAsLost) Bump(team, NS::Lost, u);
		int32_t killer = Doors::NO_UNIT;
		if (attackerTeam >= 0 && attackerTeam != team && attackerTeam != gaia && !teamHandler.AlliedTeams(team, attackerTeam)) {
			killer = attackerTeam;
			if (u.countsAsLost) Bump(killer, NS::Kills, u);
			// a fallen aircraft or cargo: CUnit::DoDamage counts only a unit that is dead at the hit
			if (u.countsAsLost && !direct) teamHandler.Team(killer)->GetCurrentStats().unitsKilled++;   // KT1 lint: allow direct-write the native counter's missing case
		}
		// 15-054: preserve the deciding kill across delayed defeat cleanup.
		// Zero means no enemy credit. Team zero is encoded as one.
		const int32_t original = static_cast<int32_t>(Doors::ParamOf(u, RelationsApi::SHARED_COMMAND, 0)) - 1;
		if (c == NS::Commander && teamHandler.IsValidTeam(original)) {
			// A shared commander's death can settle its original owner's
			// disconnect under the ordinary transfer-to-killer condition.
			Doors::TeamParam(original, "mch_command_killer", static_cast<float>(killer + 1));
			Doors::TeamParam(original, "mch_command_death", static_cast<float>(gs->GetLuaSimFrame() + 1));
		} else if (!teamHandler.Team(team)->isDead) {
			Doors::TeamParam(team, "mch_last_killer", static_cast<float>(killer + 1));
			if (c == NS::Commander) {
				Doors::TeamParam(team, "mch_command_killer", static_cast<float>(killer + 1));
				Doors::TeamParam(team, "mch_command_death", static_cast<float>(gs->GetLuaSimFrame() + 1));
			}
		}
		if (c != NS::Commander || !u.countsAsLost) return;
		state.commandDeaths = state.commandDeaths + 1;
		Doors::GameParam("st_cmdkill_" + std::to_string(state.commandDeaths),
			std::to_string(gs->GetLuaSimFrame()) + "," + std::to_string(team) + "," + std::to_string(killer), Doors::PUBLIC);
		Doors::GameParam("st_cmdkills", static_cast<float>(state.commandDeaths), Doors::PUBLIC);
	}

	NS::State state;
	std::vector<NS::Class> classOf;   // by unit def
	std::vector<uint32_t> classesOf;   // by unit def: every class it counts in (audit-score-stats)
};

} // namespace

int32_t MatchStatsApi::KillerOf(const CUnit& unit, int32_t attackerTeam) {
	if (attackerTeam >= 0) return attackerTeam;
	if (CargoKiller::now.active) return CargoKiller::now.team;
	Core::Damage::CrashKill k;
	return Damage::CrashKillOf(unit.id, k) ? k.team : Doors::NO_UNIT;
}

bool MatchStatsApi::FightingAt(int32_t team, int32_t frame, Core::MatchStats::Fighting& out) {
	const auto* sample = live != nullptr ? live->Counts().At(team, frame) : nullptr;
	if (sample == nullptr) return false;
	out = *sample;
	return true;
}

bool MatchStatsApi::ClassSeries(int32_t team, std::vector<int32_t>& out) {
	out.clear();
	if (live == nullptr) return false;
	const auto& series = live->Counts().series;
	const auto it = series.find(team);
	if (it == series.end()) return false;
	out = it->second;
	return true;
}

// ORDER: 4830, no phase: an H07 pass
KT1_REGISTER_SYSTEM(MatchStats, 4830, MatchStats)

} // namespace KT1
