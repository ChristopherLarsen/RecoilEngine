/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule MatchOptions: see OptionsPasses.h.
// KT1 lint: allow direct-write the gadgets' writes; the passes run only while the rule is on

#include "OptionsPasses.h"

#include "Game/Game.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "System/Log/ILog.h"

namespace KT1::OptionsPasses {

namespace MO = Core::MatchOptions;

namespace {

constexpr const char* OPTIONS = "Match options";
constexpr const char* GAME = "Game options";
constexpr double OPTIONS_LAYER = -50, GAME_LAYER = -20;   // KT1 lint: allow double,number-label the gadgets' layers

std::string Shown(const Book& b, const std::string& id) {
	const auto it = b.resolved.result.config.find(id);
	return it != b.resolved.result.config.end() ? MO::Text(it->second, b.registry.formatNumber) : "nil";
}
bool Submitted(const Book& b, const std::string& id) { return b.resolved.submitted.count(id) != 0; }

void Begin(Book& b) {   // mch_options.lua: as it loaded and at its Initialize
	const MO::Result& r = b.resolved.result;
	for (const std::string& d : b.resolved.dropped) LOG("[MCH] development run: option %s is not valid, default used", d.c_str());
	if (!r.ok) LOG("[MCH] CONFIG INVALID option=%s reason=%s", r.err.option.c_str(), r.err.reason.c_str());
	if (MatchFacts::Option("mch_owner_probe") == "1") LOG("[MCHOWNER] owner=native sim_text=%s", MO::SimText(b.registry, r.config).c_str());
	std::string parts;
	for (const MO::Option& o : b.registry.options) {
		Publish(o.id, b.resolved.result.config[o.id]);
		if (!Submitted(b, o.id)) continue;
		Doors::GameParam("mch_set_" + o.id, 1.0f);   // the unsynced readers act on given options only
		parts += (parts.empty() ? "" : " ") + o.id + "=" + Shown(b, o.id);
	}
	LOG("[MCH] options (%s): %s; rated=%s%s", r.ok ? "valid" : "INVALID", parts.empty() ? "all defaults" : parts.c_str(), r.rated ? "true" : "false",
		b.resolved.lenient ? " (development run, mch_lenient: domains not enforced)" : "");
}

void First(Book& b) {   // game_options.lua: the first step
	for (int t = 0; t < teamHandler.ActiveTeams(); ++t) {
		if (t == teamHandler.GaiaTeamID()) continue;
		CTeam* team = teamHandler.Team(t);   // the engine never shares: a surplus moves in the economy's settle only (MCH-004 R4)
		team->resShare.metal = 1.0f;         // DESIGN: the level that leaves nothing to share
		team->resShare.energy = 1.0f;        // DESIGN: the level that leaves nothing to share
	}
	const auto Option = [&b](const char* id, const char* none) { return Submitted(b, id) ? Shown(b, id) : std::string(none); };
	const std::optional<std::string> fog = MatchFacts::Given("fog");
	const bool fogOff = fog && *fog != "1" && *fog != "true";
	if (fogOff)   // INT-007 fog_mode none: every army sees the whole map and all on it
		for (int a = 0; a < teamHandler.ActiveAllyTeams(); ++a) losHandler->SetGlobalLOS(a, true);
	const float truce = MatchFacts::ToNumber(MatchFacts::Given("truce").value_or("")).value_or(0.0f);
	LOG("[OPTIONS] cap %s, start %s, restrictions %s, surplus %s, locked %s, truce %s s, fog %s", Option("unit_cap", "nil").c_str(),
		MatchFacts::Given("start_resources").value_or("-").c_str(), MatchFacts::Given("restrictions").value_or("-").c_str(),
		Option("overflow_default", "nil").c_str(), Option("team_lock", "false").c_str(),
		MO::Text(MO::Value::Number(truce), b.registry.formatNumber).c_str(), fogOff ? "off" : "on");
}

// a restricted unit's upgrade button goes; the build buttons stay, dimmed (bld_reasons)
void Hide(const Book& b, int32_t id) {
	CUnit* u = Doors::Unit(id);
	if (u == nullptr) return;
	const auto to = b.setup.upgradeTo.find(u->unitDef->id);
	if (to == b.setup.upgradeTo.end() || !MO::Restricted(b.setup, to->second)) return;
	const auto& list = u->commandAI->possibleCommands;
	for (size_t i = 0; i < list.size(); ++i) {
		if (list[i]->id != MO::CMD_UPGRADE) continue;
		u->commandAI->RemoveCommandDescription(static_cast<unsigned>(i));
		return;
	}
}

int Yes(lua_State* L, bool v) {
	lua_pushboolean(L, v);
	return 1;
}

int PreDamaged(const Book& b, lua_State* L, int first) {   // unit, def, team, damage, paralyzer, weapon, projectile, attacker, its def, its team
	constexpr int TEAM = 2, DAMAGE = 3, ATTACKER_TEAM = 9;   // DESIGN: the call-in's arguments
	const int32_t attacker = lua_isnumber(L, first + ATTACKER_TEAM) ? lua_toint(L, first + ATTACKER_TEAM) : -1;
	const bool truce = Truce(b.setup, attacker, luaL_checkint(L, first + TEAM));
	lua_pushnumber(L, truce ? 0.0f : lua_tonumber(L, first + DAMAGE));
	if (!truce) return 1;   // No impulse override outside a truce.
	lua_pushnumber(L, 0.0f);
	return 2;                                 // DESIGN: damage, impulse
}

} // namespace

void List(std::vector<Rule::LuaPass>& out) {
	if (!MatchFacts::SetupMenu()) out.push_back({OPTIONS, OPTIONS_LAYER, {"Initialize", "GameFrame"}});
	out.push_back({GAME, GAME_LAYER, {"AllowUnitCreation", "AllowCommand", "UnitCreated", "UnitPreDamaged", "GameFrame"}});
}

void Publish(const std::string& id, const MO::Value& v) {
	if (id == "cheats" && v.kind == MO::Value::Kind::Bool) gs->cheatEnabled = v.b;   // port 02-073: the match option fixes the cheat flag at launch, as the original's lobby does
	switch (v.kind) {
		case MO::Value::Kind::Bool: Doors::GameParam("mch_" + id, v.b ? 1.0f : 0.0f); break;
		case MO::Value::Kind::Number: Doors::GameParam("mch_" + id, v.n); break;
		case MO::Value::Kind::String: Doors::GameParam("mch_" + id, v.s); break;
		case MO::Value::Kind::Nil: break;
	}
}

bool Truce(const MO::Setup& s, int32_t a, int32_t t) {
	const bool allied = a >= 0 && t >= 0 && teamHandler.IsValidTeam(a) && teamHandler.IsValidTeam(t) &&
		MO::TruceAllied(a, t, [](int from, int to) { return teamHandler.AlliedTeams(from, to); });
	return MO::Truce(s, a >= 0 && t >= 0, allied, gs->GetLuaSimFrame());
}

void Frame(Book& b, const std::string& pass, int32_t f) {
	if (pass == OPTIONS) {
		if (f < 1 || b.started) return;
		b.started = true;                                  // R5: frozen from the first step
		if (b.resolved.result.ok) return;
		LOG("[MCH] match not created: invalid configuration");
		game->GameEnd({});
		return;
	}
	for (const int32_t id : b.hide) Hide(b, id);
	b.hide.clear();
	if (f == 1) First(b);
}

int CallIn(Book& b, const std::string& pass, const std::string& callin, lua_State* L, int first) {
	constexpr int COMMAND = 3;   // DESIGN: unit, def, team, command
	if (callin == "Initialize") Begin(b);
	else if (callin == "AllowUnitCreation") return Yes(L, MO::AllowUnitCreation(b.setup, luaL_checkint(L, first)));
	else if (callin == "AllowCommand") return Yes(L, MO::AllowCommand(b.setup, luaL_checkint(L, first + 1), luaL_checkint(L, first + COMMAND)));
	else if (callin == "UnitPreDamaged") return PreDamaged(b, L, first);
	else if (callin == "UnitCreated" && b.setup.restrict) b.hide.push_back(luaL_checkint(L, first));
	return 0;
}

} // namespace KT1::OptionsPasses
