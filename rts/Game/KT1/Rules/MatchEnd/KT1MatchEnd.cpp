/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: MatchEnd (version 1; LUA-FREE S27). Defeat, victory, draw, recall votes, resignation and the match end.
//
// Replaces:   LuaRules/Gadgets/game_end.lua (REQ CMD-013, MCH-002, MCH-020). While it is on that gadget hands its call-ins over at its own
//             place, keeps GG.Mch.Victory as a view, and gives a function that hears of defeats and the end in the Lua's order.
// Switch:     mod option kt1_matchend (default off)
// Config:     none: the values (Values, in steps) and the unit kinds (Kinds) come from the gadget, and are saved
// Timer:      KT1::MatchEnd
// Lua:        Spring.KT1.MatchEnd, synced callers only (below PushLua)
// Synced:     yes; saved (Persist::Saved)
//
// Differences from the Lua: none intended.

#include <string>
#include <vector>

#include "ExternalAI/SkirmishAIHandler.h"
#include "Game/KT1/Core/MatchEnd/MatchEnd.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Rules/MatchEnd/MatchEndApi.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaRulesParams.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Log/ILog.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace ME = Core::MatchEnd;

namespace {

constexpr const char* NAME = "MatchEnd";
enum Arg { A1 = 1, A2, A3, A4 };

class MatchEnd : public Rule {
public:
	MatchEnd() : Rule({NAME, 1, true, "LuaRules/Gadgets/game_end.lua", false, false, true, Core::Registry::Persist::Saved}) {}
	void Start() override { CTimeProfiler::RegisterTimer("KT1::MatchEnd"); }
	void PushLua(lua_State* L) override;
	uint32_t SaveVersion() const override { return ME::SAVE_VERSION; }
	void Save(Core::Registry::Writer& w) const override {
		ME::State copy = state;
		Core::Registry::WalkOut a(w);
		a(copy);
	}
	bool Load(Core::Registry::Reader& r, uint32_t version) override {
		if (version != ME::SAVE_VERSION) return false;
		Core::Registry::WalkIn a(r);
		a(state);
		return a.Ok();
	}
	static MatchEnd* Find() {
		Rule* r = Registry::Get().Find(NAME);
		return (r != nullptr && r->SwitchMode() == Mode::On) ? static_cast<MatchEnd*>(r) : nullptr;
	}
	ME::State state;
};

// the engine as Core sees it; what others hear of goes to the gadget's function (a call's last argument), at once
class EngineWorld final : public ME::World {
public:
	EngineWorld(lua_State* state_, int tell_, const ME::State& book_) : L(state_), tell(tell_), book(book_) {}

	std::vector<int32_t> Teams() const override {
		std::vector<int32_t> out;
		for (int t = 0; t < teamHandler.ActiveTeams(); ++t) if (t != teamHandler.GaiaTeamID()) out.push_back(t);
		return out;
	}
	bool HasAI(int32_t t) const override { return skirmishAIHandler.HasSkirmishAIsInTeam(t); }
	int32_t AllyTeam(int32_t t) const override { return teamHandler.AllyTeam(t); }
	bool Allied(int32_t a, int32_t b) const override { return a == b || (teamHandler.AlliedTeams(a, b) && teamHandler.AlliedTeams(b, a)); }
	bool Civilian(int32_t t) const override {
		const LuaRulesParams::Params& params = teamHandler.Team(t)->modParams;
		const auto it = params.find("mch_civilian");
		const float* v = it != params.end() ? std::get_if<float>(&it->second.value) : nullptr;
		return v != nullptr && *v == 1;
	}
	int32_t Kinds(const CUnit& u) const {
		const size_t id = static_cast<size_t>(u.unitDef->id);
		return id < book.kinds.size() ? book.kinds[id] : 0;
	}
	bool AnyBuilt(int32_t t, int32_t any, int32_t never) const override {
		for (const CUnit* u : unitHandler.GetUnitsByTeam(t)) {
			if (Fakes::Is(u) || !(u->buildProgress >= 1)) continue;   // a dying unit counts until it is removed (R1)
			const int32_t k = Kinds(*u);
			if ((any == 0 || (k & any) != 0) && (k & never) == 0) return true;
		}
		return false;
	}
	void Kill(int32_t t, bool reclaimed, int32_t only) const {
		std::vector<int32_t> ids;
		for (const CUnit* u : unitHandler.GetUnitsByTeam(t)) if (!Fakes::Is(u) && (only == 0 || (Kinds(*u) & only) != 0)) ids.push_back(u->id);
		for (const int32_t id : ids) {
			CUnit* u = unitHandler.GetUnit(static_cast<unsigned>(id));
			if (u != nullptr) u->ForcedKillUnit(nullptr, false, reclaimed, -CSolidObject::DAMAGE_KILLED_LUA);   // KT1 lint: allow direct-write the rule has no check mode
		}
	}
	void DestroyAll(int32_t t) override { Kill(t, false, 0); }
	void Depart(int32_t t) override { Kill(t, true, ME::COMMAND); }
	void KillTeam(int32_t t) override { if (CTeam* team = teamHandler.Team(t)) team->Died(); }
	void Param(int32_t t, const char* key, const std::string& value) override {
		LuaRulesParams::Param& p = teamHandler.Team(t)->modParams[key];
		p.value.emplace<std::string>(value);
	}
	void Param(int32_t t, const char* key, float value, bool all) override {
		LuaRulesParams::Param& p = teamHandler.Team(t)->modParams[key];
		p.value.emplace<float>(value);
		if (all) p.los = LuaRulesParams::RULESPARAMLOS_PRIVATE | LuaRulesParams::RULESPARAMLOS_PUBLIC;
	}
	void Log(const std::string& text) override { Text("log", text); }
	void Say(const std::string& text) override { Text("say", text); }
	void Event(const char* kind, int32_t f, int32_t t) override {
		Ready("event");
		lua_pushstring(L, kind);
		lua_pushnumber(L, static_cast<float>(f));
		if (t >= 0) lua_pushnumber(L, static_cast<float>(t));
		else lua_pushnil(L);
		Call(A4);
	}
	void EventSet(const char* kind, int32_t f, const std::string& set) override {
		Ready("event");
		lua_pushstring(L, kind);
		lua_pushnumber(L, static_cast<float>(f));
		lua_pushstring(L, set.c_str());
		Call(A4);
	}
	void Defeated(int32_t t, int32_t f) override {
		Ready("defeat");
		lua_pushnumber(L, static_cast<float>(t));
		lua_pushnumber(L, static_cast<float>(f));
		Call(A3);
	}
	void Over(const std::vector<int32_t>& winners, const std::string& how) override {
		Ready("over");
		lua_createtable(L, static_cast<int>(winners.size()), 0);
		for (size_t i = 0; i < winners.size(); ++i) {
			lua_pushnumber(L, static_cast<float>(winners[i]));
			lua_rawseti(L, -2, static_cast<int>(i) + 1);
		}
		lua_pushstring(L, how.c_str());
		Call(A3);
	}

private:
	void Ready(const char* what) {
		lua_checkstack(L, LUA_MINSTACK);
		lua_pushvalue(L, tell);
		lua_pushstring(L, what);
	}
	void Text(const char* what, const std::string& text) {
		Ready(what);
		lua_pushstring(L, text.c_str());
		Call(A2);
	}
	void Call(int args) {
		if (lua_pcall(L, args, 0, 0) == 0) return;
		LOG_L(L_ERROR, "[KT1] MatchEnd: %s", lua_tostring(L, -1));
		lua_pop(L, 1);
	}
	lua_State* L;
	int tell;
	const ME::State& book;
};

MatchEnd* Self(lua_State* L) {
	MatchEnd* r = CLuaHandle::GetHandleSynced(L) ? MatchEnd::Find() : nullptr;
	if (r == nullptr) luaL_error(L, "KT1.MatchEnd is off or not asked by synced code");
	return r;
}
int Int(lua_State* L, int i) { return luaL_checkint(L, i); }

// the call's own frame: the function is its last argument
struct Asked {
	Asked(lua_State* L, MatchEnd* r) : world(L, lua_gettop(L), r->state), book(r->state, world) { luaL_checktype(L, lua_gettop(L), LUA_TFUNCTION); }
	EngineWorld world;
	ME::Book book;
};

float Num(lua_State* L, const char* key) {
	lua_getfield(L, A1, key);
	const float v = lua_tofloat(L, -1);
	lua_pop(L, 1);
	return v;
}
int LValues(lua_State* L) {   // { check, confirm, end_delay, grace, keep, vote_window, ... } in steps
	MatchEnd* r = Self(L);
	luaL_checktype(L, A1, LUA_TTABLE);
	ME::Values& v = r->state.values;
	const auto I = [L](const char* key) { return static_cast<int32_t>(Num(L, key)); };
	v = {I("check"), I("confirm"), I("end_delay"), I("grace"), I("keep"), Num(L, "vote_window"), Num(L, "first_request_after"),
		Num(L, "requester_wait"), Num(L, "team_wait"), I("unanimous_team_max"), I("large_team_no_allowed"), Num(L, "recall_forbidden") != 0};
	return 0;
}
int LKinds(lua_State* L) {   // t[defID] = UnitKind bits
	MatchEnd* r = Self(L);
	luaL_checktype(L, A1, LUA_TTABLE);
	const int n = unitDefHandler->NumUnitDefs();
	r->state.kinds.assign(static_cast<size_t>(n) + 1, 0);
	for (int id = 1; id <= n; ++id) {
		lua_rawgeti(L, A1, id);
		if (lua_isnumber(L, -1)) r->state.kinds[static_cast<size_t>(id)] = lua_toint(L, -1);
		lua_pop(L, 1);
	}
	return 0;
}
int LBegin(lua_State* L) {   // (mode, tell)
	MatchEnd* r = Self(L);
	const std::string mode = luaL_checkstring(L, A1);
	Asked(L, r).book.Begin(mode);
	return 0;
}
int LReset(lua_State* L) { Asked(L, Self(L)).book.Reset(); return 0; }   // (tell)
int LFrame(lua_State* L) {   // (f, common, allied_victory, tell)
	MatchEnd* r = Self(L);
	ScopedTimer t(hashString("KT1::MatchEnd"));
	const int f = Int(L, A1);
	const bool common = lua_toboolean(L, A2), allied = lua_toboolean(L, A3);
	Asked(L, r).book.Frame(f, common, allied);
	return 0;
}
int Answer(lua_State* L, const char* why) {   // true, or false and why
	lua_pushboolean(L, why == nullptr);
	if (why != nullptr) lua_pushstring(L, why);
	return why == nullptr ? 1 : 2;   // DESIGN: the values pushed   // DESIGN: the values pushed
}
int LDraw(lua_State* L) { const int t = Int(L, A1); const bool on = lua_toboolean(L, A2); return Answer(L, Asked(L, Self(L)).book.Draw(t, on, gs->frameNum)); }
int LRecall(lua_State* L) { const int t = Int(L, A1); return Answer(L, Asked(L, Self(L)).book.RequestRecall(t, gs->frameNum)); }
int LVote(lua_State* L) { const int t = Int(L, A1); const bool yes = lua_toboolean(L, A2); return Answer(L, Asked(L, Self(L)).book.Cast(t, yes, gs->frameNum)); }
int LResign(lua_State* L) {   // (team, tell)
	const int t = Int(L, A1);
	lua_pushboolean(L, Asked(L, Self(L)).book.Resign(t));
	return 1;
}
int LRefusal(lua_State* L) {   // (team, f, tell) -> why | nil
	const int t = Int(L, A1), f = Int(L, A2);
	const char* why = Asked(L, Self(L)).book.Refusal(t, static_cast<float>(f));
	if (why != nullptr) lua_pushstring(L, why);
	else lua_pushnil(L);
	return 1;
}
int LInPlay(lua_State* L) {   // () -> list   (team) -> bool
	const MatchEnd* r = Self(L);
	if (lua_isnumber(L, A1)) {
		lua_pushboolean(L, r->state.inPlay.count(Int(L, A1)) > 0);
		return 1;
	}
	lua_createtable(L, static_cast<int>(r->state.inPlay.size()), 0);
	int i = 0;
	for (const int32_t t : r->state.inPlay) {
		lua_pushnumber(L, static_cast<float>(t));
		lua_rawseti(L, -2, ++i);
	}
	return 1;
}
int LState(lua_State* L) {   // -> endingAt | nil (-1: ended), drawAt | nil, proposal frame | nil, votes
	const MatchEnd* r = Self(L);
	const auto Push = [L](const std::optional<int32_t>& v) {
		if (v) lua_pushnumber(L, *v == ME::NEVER ? -1.0f : static_cast<float>(*v));   // DESIGN: -1 never
		else lua_pushnil(L);
	};
	Push(r->state.endingAt);
	Push(r->state.drawAt);
	Push(r->state.proposal ? std::optional<int32_t>(r->state.proposal->frame) : std::nullopt);
	lua_pushnumber(L, static_cast<float>(r->state.votes.size()));
	return 4;   // DESIGN: the values pushed
}
int LMode(lua_State* L) {   // (mode | nil) -> mode
	MatchEnd* r = Self(L);
	if (lua_isstring(L, A1)) r->state.mode = lua_tostring(L, A1);
	lua_pushstring(L, r->state.mode.c_str());
	return 1;
}
int LTest(lua_State* L) { Self(L)->state.test = lua_toboolean(L, A1); return 0; }
int LHuman(lua_State* L) {   // (team) -> bool   (team, bool | nil) sets the override
	MatchEnd* r = Self(L);
	const int t = Int(L, A1);
	if (lua_gettop(L) >= A2) {
		if (lua_isnil(L, A2)) r->state.human.erase(t);
		else r->state.human[t] = lua_toboolean(L, A2);
	}
	const auto o = r->state.human.find(t);
	lua_pushboolean(L, o != r->state.human.end() ? o->second : !skirmishAIHandler.HasSkirmishAIsInTeam(t));
	return 1;
}

void MatchEnd::PushLua(lua_State* L) {
	static constexpr luaL_Reg DOORS[] = {{"Values", LValues}, {"Kinds", LKinds}, {"Begin", LBegin}, {"Reset", LReset}, {"Frame", LFrame},
		{"Draw", LDraw}, {"Recall", LRecall}, {"Vote", LVote}, {"Resign", LResign}, {"Refusal", LRefusal}, {"InPlay", LInPlay},
		{"State", LState}, {"Mode", LMode}, {"Test", LTest}, {"Human", LHuman}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace

namespace MatchEndApi {
bool Human(int32_t team) {
	const MatchEnd* r = MatchEnd::Find();
	if (r != nullptr) {
		const auto o = r->state.human.find(team);
		if (o != r->state.human.end()) return o->second;
	}
	return !skirmishAIHandler.HasSkirmishAIsInTeam(team);
}
std::vector<int32_t> InPlay() {
	const MatchEnd* r = MatchEnd::Find();
	return r != nullptr ? std::vector<int32_t>(r->state.inPlay.begin(), r->state.inPlay.end()) : std::vector<int32_t>();
}
bool Ending() {
	const MatchEnd* r = MatchEnd::Find();
	return r != nullptr && r->state.endingAt.has_value();
}
} // namespace MatchEndApi

// ORDER: 4770, with the rules called from their gadgets' call-ins
KT1_REGISTER_SYSTEM(MatchEnd, 4770, MatchEnd)

} // namespace KT1
