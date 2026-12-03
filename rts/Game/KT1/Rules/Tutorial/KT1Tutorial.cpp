/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Tutorial (version 1). The director of the guided first game (Q05).
//
// Replaces:   LuaRules/Gadgets/tut_director.lua: an H07 pass keeps its place ("Tutorial director", layer 150), in a match with the mod option
//             tutorial = 1 only. The steps' logic: Core/Tutorial. The interface (tut_ui.lua) reads the tut_* game rules parameters
// Switch:     mod option kt1_tutorial (default off; on where the archive has gamedata/kt1/defaults/tutorial-v1.txt)
// Config:     data table gamedata/tut_script
// Timer:      KT1::Tutorial
// Lua:        none. Players' messages: "tut:ack", "tut:skip", "tut:end", "tut:ev:<event>". Log lines: "[TUT] ..." (the acceptance reads them)
// Synced:     yes; saved (Persist::Saved)
//
// Differences from the Lua: none intended.
// KT1 lint: allow direct-write the gadget's writes; the rule has no check mode
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Core/Tutorial/Tutorial.h"
#include "Game/KT1/Data/LuaParams.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "Game/KT1/Rules/MatchStart/MatchStartApi.h"
#include "Game/KT1/Rules/Placement/PlacementApi.h"
#include "Game/KT1/Rules/Tutorial/TutorialScript.h"
#include "Lua/LuaUtils.h"
#include "Map/Ground.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandQueue.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/Log/ILog.h"
#include "System/SpringMath.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {
namespace {

namespace CT = Core::Tutorial;
constexpr const char* NAME = "Tutorial";
constexpr const char* PASS = "Tutorial director";
constexpr double LAYER = 150;                  // KT1 lint: allow double,number-label the gadget's layer
constexpr int32_t KILL_LOG = 10;               // DESIGN: seconds between the lines of a kill step, scripted runs only
constexpr int32_t REPLY = 2;                   // DESIGN: UnitPreDamaged's damage and impulse
enum Arg { A0 = 0, A1, A2, A3 };

bool IsCommand(const UnitDef& ud) { return Data::ParamIs(ud.customParams, "command_unit", "1"); }

class EngineWorld final : public CT::World {
public:
	int32_t Frame() const override { return gs->GetLuaSimFrame(); }
	float Height(float x, float z) const override { return CGround::GetHeightReal(x, z); }
	void Turn(float angle, float& cosine, float& sine) const override {
		cosine = math::cos(angle);
		sine = math::sin(angle);
	}
	std::vector<CT::Pos> MexPoints() const override {
		std::vector<Core::Placement::Deposit> points;
		float cell = 0;
		Placement::GetPoints(points, cell);
		std::vector<CT::Pos> out;
		for (const auto& p : points) out.push_back({p.x, p.z});
		return out;
	}
	int32_t Command(int32_t team) const override {
		for (const int32_t id : Doors::TeamUnits(team)) {
			const CUnit* u = Doors::Unit(id);
			if (u != nullptr && IsCommand(*u->unitDef)) return id;
		}
		return CT::NONE;
	}
	bool Place(int32_t unit, CT::Pos& at) const override {
		const CUnit* u = Doors::Unit(unit);
		if (u != nullptr) at = {u->pos.x, u->pos.z};
		return u != nullptr;
	}
	int32_t Built(int32_t team, const std::string& unit) const override {
		const UnitDef* def = unitDefHandler->GetUnitDefByName(unit);
		int32_t n = 0;
		if (def == nullptr) return 0;
		for (const int32_t id : Doors::TeamUnits(team)) {
			const CUnit* u = Doors::Unit(id);
			if (u != nullptr && u->unitDef == def && u->buildProgress >= 1) n = n + 1;
		}
		return n;
	}
	int32_t Create(const std::string& unit, float x, float z, int32_t team) override {
		const UnitDef* def = unitDefHandler->GetUnitDefByName(unit);
		const CUnit* u = def != nullptr ? Doors::Create(def, x, CGround::GetHeightReal(x, z), z, 0, team) : nullptr;
		return u != nullptr ? u->id : CT::NONE;
	}
	void Kill(int32_t unit) override {
		if (CUnit* u = Doors::Unit(unit)) Doors::Kill(*u, false, true);
	}
	void HoldFire(int32_t unit) override {
		if (CUnit* u = Doors::Unit(unit)) Doors::Order(*u, CMD_FIRE_STATE, {0});
	}
	void Grant(int32_t team, bool metal, float fraction) override {
		CTeam* t = teamHandler.Team(team);
		float& have = metal ? t->res.metal : t->res.energy;
		const float store = metal ? t->resStorage.metal : t->resStorage.energy;
		if (have < store * fraction) have = std::min(store, store * fraction);
	}
	void Param(const char* key, float value) override { Doors::GameParam(key, value, Doors::PUBLIC); }
	void Log(const std::string& text) override { LOG("[TUT] %s", text.c_str()); }
};

class Tutorial : public Rule {
public:
	Tutorial() : Rule({NAME, 1, true, "LuaRules/Gadgets/tut_director.lua", false, false, true, Core::Registry::Persist::Saved}) {}
	void Start() override {
		CTimeProfiler::RegisterTimer("KT1::Tutorial");
		state = {};
		script = {};
		const auto table = Asked() ? MatchFacts::Table("gamedata/tut_script") : std::nullopt;
		if (table) script = TutorialRule::ReadScript(*table);
		else if (Asked()) LOG_L(L_ERROR, "[KT1] %s: the data table gamedata/tut_script is missing", NAME);
	}
	void LuaPasses(std::vector<LuaPass>& out) const override {
		if (Asked()) out.push_back({PASS, LAYER, {"Initialize", "GameStart", "GameFrame", "UnitDestroyed", "UnitPreDamaged", "AllowCommand", "RecvLuaMsg"}});
	}
	void RunPass(const std::string&, int f) override {
		const ScopedTimer timer(hashString("KT1::Tutorial"));
		CT::Director director(script, state, world);
		LogKill(director, f);
		if (!director.Frame(f) || MatchFacts::Option("tut_quit") != "1") return;
		LOG("[M0] autotest finished, quitting");
		gu->globalQuit = true;   // quitforce
	}
	int PassCallIn(const std::string&, const std::string& callin, lua_State* L, int first) override;
	uint32_t SaveVersion() const override { return CT::SAVE_VERSION; }
	void Save(Core::Registry::Writer& w) const override {
		CT::State copy = state;
		Core::Registry::WalkOut a(w);
		a(copy);
	}
	bool Load(Core::Registry::Reader& r, uint32_t version) override {
		if (version != CT::SAVE_VERSION) return false;
		CT::State read;
		Core::Registry::WalkIn a(r);
		a(read);
		if (!a.Ok()) return false;
		state = std::move(read);
		return true;
	}

private:
	static bool Asked() { return MatchFacts::Option("tutorial") == "1"; }
	void Ready(CT::Director& director);
	void Begin(CT::Director& director);
	void LogKill(const CT::Director& director, int32_t f) const;
	std::string TargetText(const CUnit& target) const;

	CT::Script script;
	CT::State state;
	EngineWorld world;
};

void Tutorial::Ready(CT::Director& director) {
	const MatchFacts::Sender first = MatchFacts::Player(0);
	const int32_t team = first.known ? first.team : 0, gaia = teamHandler.GaiaTeamID();
	int32_t enemy = gaia;
	for (int32_t t = 0; t < teamHandler.ActiveTeams() && enemy == gaia; ++t)
		if (t != team && t != gaia && !teamHandler.AlliedTeams(t, team)) enemy = t;
	director.Ready(team, enemy);
}

void Tutorial::Begin(CT::Director& director) {
	const float3 start = teamHandler.Team(state.team)->GetStartPos();
	float x = start.x, y = start.y, z = start.z;
	MatchStartApi::Spawned(state.team, x, y, z);
	director.Begin(x, z);
}

int Tutorial::PassCallIn(const std::string&, const std::string& callin, lua_State* L, int first) {
	constexpr size_t HEAD = 4;   // DESIGN: "tut:"
	CT::Director director(script, state, world);
	const auto Command = [L, first] {   // the unit's def when it is a command unit
		const UnitDef* ud = unitDefHandler->GetUnitDefByID(luaL_checkint(L, first + A1));
		return ud != nullptr && IsCommand(*ud) ? ud : nullptr;
	};
	if (callin == "Initialize") Ready(director);
	else if (callin == "GameStart") Begin(director);
	else if (callin == "UnitDestroyed") {
		const UnitDef* ud = Command();
		director.Destroyed(luaL_checkint(L, first), luaL_checkint(L, first + A2), ud != nullptr ? ud->name : std::string());
	} else if (callin == "UnitPreDamaged") {
		if (!director.Shields(luaL_checkint(L, first + A2), Command() != nullptr)) return 0;
		lua_pushnumber(L, 0);
		lua_pushnumber(L, 0);
		return REPLY;
	} else if (callin == "AllowCommand") {
		if (luaL_checkint(L, first + A3) != CMD_SELFD || !director.Shields(luaL_checkint(L, first + A2), Command() != nullptr)) return 0;
		lua_pushboolean(L, false);
		return 1;
	} else {   // RecvLuaMsg(msg, player): the tutorial's player alone
		const std::string msg = luaL_checkstring(L, first);
		if (msg.compare(0, HEAD, "tut:") != 0) return 0;
		const MatchFacts::Sender from = MatchFacts::Player(luaL_checkint(L, first + A1));
		if (from.known && !from.spectator && from.team == state.team) director.Message(msg.substr(HEAD));
	}
	return 0;
}

std::string Tutorial::TargetText(const CUnit& target) const {
	const CUnit* armed = nullptr;
	float best = 0;
	for (const int32_t id : Doors::TeamUnits(state.team)) {
		const CUnit* u = Doors::Unit(id);
		if (u == nullptr || !u->unitDef->HasWeapons() || IsCommand(*u->unitDef)) continue;
		const float d = u->pos.distance2D(target.pos);
		if (armed != nullptr && d >= best) continue;
		armed = u;
		best = d;
	}
	std::string order = "none";
	if (armed != nullptr && !Doors::Queue(*armed).empty()) order = std::to_string(Doors::Queue(*armed).front().GetID());
	char text[200];   // DESIGN: longer than the line
	std::snprintf(text, sizeof(text), "target %d hp %.0f/%.0f, nearest armed %s at %.0f (order %s, range %s)", target.id, target.health, target.maxHealth,
		armed != nullptr ? std::to_string(armed->id).c_str() : "nil", armed != nullptr ? best : CT::NONE, order.c_str(),
		armed != nullptr ? std::to_string(static_cast<int>(armed->unitDef->maxWeaponRange)).c_str() : "-");
	return text;
}

// scripted runs (tut_bot): every 10 s of a kill step the targets and the nearest armed unit of the player
void Tutorial::LogKill(const CT::Director& director, int32_t f) const {
	const std::string bot = MatchFacts::Option("tut_bot");
	if (bot.empty() || bot == "0" || f % (KILL_LOG * GAME_SPEED) != 0) return;
	const CT::Step* step = director.Checked(f);
	if (step == nullptr || step->kind != "kill") return;
	std::string text;
	for (const int32_t id : state.targets)
		if (const CUnit* u = Doors::Unit(id)) text += (text.empty() ? "" : "; ") + TargetText(*u);
	LOG("[TUT] kill check f=%d: %s", f, text.empty() ? "no targets" : text.c_str());
}

} // namespace

// ORDER: 4850, no phase: its pass
KT1_REGISTER_SYSTEM(Tutorial, 4850, Tutorial)

} // namespace KT1
