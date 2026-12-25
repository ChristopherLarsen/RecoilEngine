/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: MatchEnd (version 2; LUA-FREE S27). Defeat, victory, draw, recall votes, resignation and the match end.
//
// Replaces:   LuaRules/Gadgets/game_end.lua (REQ CMD-013, MCH-002, MCH-020). An H07 pass keeps its place ("Match end", layer 0):
//             its start, its step and the players' messages mch:draw, recall, vote, allied_victory. Each defeat is told to UnitCap
//             (the cap share), Relations (the units) and MatchObservers (the players), in that order.
// Switch:     mod option kt1_matchend (default off)
// Config:     data tables gamedata/cmd_values (match), mch_recall_roster or, design, match_times (recall); read at the pass's Initialize, saved
// Timer:      KT1::MatchEnd
// Lua:        Spring.KT1.MatchEnd, synced callers only (below PushLua)
// Synced:     yes; saved (Persist::Saved)
//
// Differences from the Lua: none intended.

#include "Game/KT1/Core/MatchEnd/ComputerArmy.h"
#include "../AI/AiApi.h"
#include <cctype>
#include <string>
#include <vector>

#include "ExternalAI/SkirmishAIHandler.h"
#include "Game/Game.h"
#include "Game/Players/Player.h"
#include "Game/Players/PlayerHandler.h"
#include "Game/KT1/Core/HudScore/Rows.h"
#include "Game/KT1/Core/MatchEnd/MatchEnd.h"
#include "Game/KT1/Core/Relations/Relations.h"
#include "Game/KT1/Core/Relations/RelationsEvents.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Host/DisplayEvents.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "Game/KT1/Rules/MatchEnd/MatchEndApi.h"
#include "Game/KT1/Rules/MatchFreeze/MatchFreezeApi.h"
#include "Game/KT1/Rules/MatchObservers/MatchObserversApi.h"
#include "Game/KT1/Rules/MatchOptions/MatchOptionsApi.h"
#include "Game/KT1/Rules/Relations/RelationsApi.h"
#include "Game/KT1/Rules/UnitCap/UnitCapApi.h"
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
constexpr int VERSION = 2;                     // DESIGN: v2 runs the gadget's call-ins itself
constexpr const char* PASS = "Match end";
constexpr double LAYER = 0;                    // KT1 lint: allow double the gadget's layer
constexpr size_t HEAD = 4;                     // DESIGN: the messages' prefix, "mch:"
constexpr size_t EVENTS = 256;                 // DESIGN: the events kept for the tests
enum Arg { A1 = 1, A2, A3 };

struct Event { std::string kind, set; int32_t frame = 0, who = -1; };   // DESIGN: -1 nobody; kept for the tests (GG.MatchEvents)

class MatchEnd : public Rule {
public:
	MatchEnd() : Rule({NAME, VERSION, true, "LuaRules/Gadgets/game_end.lua", false, false, true, Core::Registry::Persist::Saved}) {}
	void Start() override {
		CTimeProfiler::RegisterTimer("KT1::MatchEnd");
		events.clear();
	}
	void LuaPasses(std::vector<LuaPass>& out) const override {   // H07: the gadget's own place
		if (!MatchFacts::SetupMenu()) out.push_back({PASS, LAYER, {"Initialize", "GameFrame", "RecvLuaMsg"}});
	}
	void RunPass(const std::string&, int f) override;
	int PassCallIn(const std::string&, const std::string& callin, lua_State* L, int first) override;
	void UseValues(const std::string& fixture, bool roster);
	void UseKinds();
	bool AlliedVictory(int32_t team, bool on);
	void Left(uint8_t reason);
	bool Message(int32_t team, const std::string& msg);
	void Note(Event e) { if (events.size() < EVENTS) events.push_back(std::move(e)); }
	void PushLua(lua_State* L) override;
	uint32_t SaveVersion() const override { return ME::SAVE_VERSION; }
	void Save(Core::Registry::Writer& w) const override {
		ME::State copy = state;
		Core::Registry::WalkOut a(w);
		a(copy);
	}
	bool Load(Core::Registry::Reader& r, uint32_t version) override;
	static MatchEnd* Find() {
		Rule* r = Registry::Get().Find(NAME);
		return (r != nullptr && r->SwitchMode() == Mode::On) ? static_cast<MatchEnd*>(r) : nullptr;
	}
	ME::State state;
	std::vector<Event> events;   // not match state
};

// the engine as Core sees it; what others hear of is told at once
class EngineWorld final : public ME::World {
public:
	explicit EngineWorld(MatchEnd& rule) : match(rule), book(rule.state) {}

	std::vector<int32_t> Teams() const override {
		std::vector<int32_t> out;
		for (int t = 0; t < teamHandler.ActiveTeams(); ++t) if (t != teamHandler.GaiaTeamID()) out.push_back(t);
		return out;
	}
	bool HasAI(int32_t t) const override { return skirmishAIHandler.HasSkirmishAIsInTeam(t); }
	int32_t AllyTeam(int32_t t) const override { return teamHandler.AllyTeam(t); }
	bool Allied(int32_t a, int32_t b) const override { return a == b || (teamHandler.AlliedTeams(a, b) && teamHandler.AlliedTeams(b, a)); }
	bool AlliedVictory(int32_t team) const override {
		const auto& params = teamHandler.Team(team)->modParams;
		const auto it = params.find("mch_allied_victory");
		if (it == params.end()) return true;   // older saves used only the match option
		const float* on = std::get_if<float>(&it->second.value);
		return on != nullptr && *on == 1;
	}
	bool TeamsLocked() const override { return MatchOptionsApi::Yes("team_lock"); }
	bool Civilian(int32_t t) const override {
		// MatchEnd can initialize before Relations publishes the civilian team parameter.
		const auto& keys = teamHandler.Team(t)->GetAllValues();
		const auto key = keys.find("civilian");
		if (key != keys.end() && Core::Relations::CivilianKey(key->second)) return true;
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
			if ((k & ME::COMMAND) && Doors::ParamOf(*u, RelationsApi::RECALL_AT, 0.0f) > 0) continue;
			if ((any == 0 || (k & any) != 0) && (k & never) == 0) return true;
		}
		return false;
	}
	void Kill(int32_t t, bool recalled) const {
		std::vector<int32_t> ids;
		for (const CUnit* u : unitHandler.GetUnitsByTeam(t)) {
			if (Fakes::Is(u)) continue;
			if (!recalled && (Kinds(*u) & ME::WALL) != 0) continue;   // PARITY:MR6b lua/SimUtils.lua:1051-1053: the last removal leaves walls
			if (recalled) {
				const auto& params = u->unitDef->customParams;
				const auto code = params.find("eco_code");
				if (!ME::LeavesOnRecall(Kinds(*u), code == params.end() ? std::string_view{} : std::string_view(code->second))) continue;
			}
			ids.push_back(u->id);
		}
		for (const int32_t id : ids) {
			CUnit* u = unitHandler.GetUnit(static_cast<unsigned>(id));
			if (u == nullptr) continue;
			if (recalled) Doors::Kill(*u, false, true);   // KT1 lint: allow direct-write the rule has no check mode
			else Doors::KillAsHit(*u);   // PARITY: lua/SimUtils.lua:1024-1033, 1056-1058: unit:Kill(), so its aircraft fall
		}
	}
	bool WaitingToShare(int32_t t) const override { return RelationsApi::WaitingToShare(t); }
	void DestroyAll(int32_t t) override {
		RelationsApi::Removing(t);
		Kill(t, false);   // walls stay: under keep they went at the defeat
	}
	bool ReplaceByAI(int32_t t) override { return !book.test && AiApi::Takeover(t); }
	void Depart(int32_t t) override { Kill(t, true); }
	void KillTeam(int32_t t) override {
		if (CTeam* team = teamHandler.Team(t)) team->Died();
		CPlayer::UpdateControlledTeams();   // Died asks before the army is out: its player may keep an ally's, an earlier one lose it
	}
	void Param(int32_t t, const char* key, const std::string& value) override {
		LuaRulesParams::Param& p = teamHandler.Team(t)->modParams[key];
		p.value.emplace<std::string>(value);
	}
	void Param(int32_t t, const char* key, float value, bool all) override {
		LuaRulesParams::Param& p = teamHandler.Team(t)->modParams[key];
		p.value.emplace<float>(value);
		if (all) p.los = LuaRulesParams::RULESPARAMLOS_PRIVATE | LuaRulesParams::RULESPARAMLOS_PUBLIC;
	}
	void Log(const std::string& text) override { LOG("[M1] %s", text.c_str()); }
	void Say(const std::string& text) override { LOG("[MCH] %s", text.c_str()); }
	void Event(const char* kind, int32_t f, int32_t t) override { match.Note({kind, "", f, t}); }
	void EventSet(const char* kind, int32_t f, const std::string& set) override { match.Note({kind, set, f, -1}); }   // DESIGN: -1 nobody
	void Defeated(int32_t t, int32_t f) override {
		if (!book.test) Param(t, Core::HudScore::CLOSES, static_cast<float>(Core::HudScore::ClosingFrame(f, GAME_SPEED)), true);   // PARITY:MR3
		std::vector<int32_t> left;
		for (const int32_t other : book.inPlay)
			if (other != t && !Civilian(other)) left.push_back(other);   // PARITY:15-095 only surviving, non-civilian armies
		RelationsApi::Reconnected(t);
		UnitCapApi::Defeated(t, left);
		const auto how = book.defeatHow.find(t);
		if (how != book.defeatHow.end() && how->second == "recalled") DisplayEvents::Send(Core::Relations::TeamRecalled{t});   // the banner
		if (how != book.defeatHow.end() && how->second == "disconnect") RelationsApi::Abandoned(t, f);
		else RelationsApi::Defeated(t, f);
		MatchObserversApi::Defeated(t, f);
	}
	void Over(const std::vector<int32_t>& winners, const std::string& how) override {
		Doors::GameParam("mch_end_how", how);
		Log("end screen: " + how);
		if (book.test) {
			std::string set;
			for (const int32_t w : winners) set += (set.empty() ? "" : ",") + std::to_string(w);
			EventSet("test_game_over", gs->GetLuaSimFrame(), set);
			return;
		}
		std::vector<unsigned char> allies;
		for (const int32_t w : winners) if (teamHandler.ValidAllyTeam(w)) allies.push_back(static_cast<unsigned char>(w));
		game->GameEnd(allies);
		MatchFreezeApi::Freeze();
	}

private:
	MatchEnd& match;
	const ME::State& book;
};

struct Asked {
	explicit Asked(MatchEnd& r) : world(r), book(r.state, world) {}
	EngineWorld world;
	ME::Book book;
};

bool MatchEnd::Load(Core::Registry::Reader& r, uint32_t version) {
	if (version != ME::SAVE_VERSION) return false;
	Core::Registry::WalkIn a(r);
	a(state);
	if (!a.Ok()) return false;
	Asked(*this).book.RestoreParticipants();
	return true;
}

int32_t KindsOf(const UnitDef& ud) {
	const auto Param = [&ud](const char* key) {
		const auto it = ud.customParams.find(key);
		return it != ud.customParams.end() ? it->second : std::string();
	};
	int32_t k = 0;
	if (Param("command_unit") == "1") k |= ME::COMMAND;
	if (ud.IsImmobileUnit()) k |= ME::STRUCTURE;
	if (ME::KeepsArmy(Param("target_classes"), Param("eco_code"))) k |= ME::BUILDER;
	if (MatchFacts::Wall(ud.name, Param("eco_code"))) k |= ME::WALL;   // R6: walls never count
	return k;
}

void MatchEnd::UseKinds() {
	const int n = unitDefHandler->NumUnitDefs();
	state.kinds.assign(static_cast<size_t>(n) + 1, 0);
	for (int id = 1; id <= n; ++id)
		if (const UnitDef* ud = unitDefHandler->GetUnitDefByID(id)) state.kinds[static_cast<size_t>(id)] = KindsOf(*ud);
}

// the match's times; `fixture`: the development option m1_fixture's, laid over them (dev_cmd_overlay.lua)
void MatchEnd::UseValues(const std::string& fixture, bool roster) {
	using MatchFacts::At;
	const auto cmd = MatchFacts::Table("gamedata/cmd_values"), recall = MatchFacts::Table(roster ? "gamedata/mch_recall_roster" : "gamedata/match_times");
	const auto fixtures = fixture.empty() ? std::nullopt : MatchFacts::Table("gamedata/cmd_fixtures");
	if (!cmd || !recall) LOG_L(L_ERROR, "[KT1] %s: a data table of the match times is missing", NAME);
	const Data::Node* base = At(cmd ? &*cmd : nullptr, "match");
	const Data::Node* over = At(At(fixtures ? &*fixtures : nullptr, fixture.c_str()), "match");
	const Data::Node* rec = roster ? (recall ? &*recall : nullptr) : At(recall ? &*recall : nullptr, "recall");
	const auto Match = [&](const char* key) { return MatchFacts::Number(over, key, MatchFacts::Number(base, key, 0)); };
	const auto Rec = [&](const char* key) { return MatchFacts::Number(rec, key, 0); };
	const auto Steps = [&](const char* key) { return Rec(key) * static_cast<float>(GAME_SPEED); };
	ME::Values& v = state.values;
	v.check = static_cast<int32_t>(Match("check_period") * static_cast<float>(MatchFacts::FramesPerTick()));
	v.confirm = MatchFacts::Frames(Match("victory_confirm"));
	v.endDelay = MatchFacts::Frames(Match("end_delay"));
	v.grace = MatchFacts::Frames(Match("defeat_grace"));
	v.keep = MatchFacts::Frames(Rec("keep_removal_delay"));   // MCH-006 R3: none on the design layer
	v.voteWindow = Steps("vote_window");
	v.firstRequest = Steps("first_request_after");
	v.requesterWait = Steps("requester_wait");
	v.teamWait = Steps("team_wait");
	v.unanimousMax = static_cast<int32_t>(Rec("unanimous_team_max"));
	v.largeNo = static_cast<int32_t>(Rec("large_team_no_allowed"));
	v.recallForbidden = MatchFacts::Option("recall_forbidden") == "1";
}

namespace {
bool Commanded(int32_t t, bool now) {   // by a connected player, or (!now) by any player ever
	for (int p = 0; p < playerHandler.ActivePlayers(); ++p) {
		const CPlayer* c = playerHandler.Player(p);
		if (c->team == t && (now ? ME::CommandsNow(c->active, c->spectator) : ME::CommandedEver(c->spectator, c->StartedAsPlayer()))) return true;
	}
	return false;
}

// 15-056: the steps an abandoned army is kept for a player to come back: the lobby's disconnect delay
int32_t DisconnectWait() {
	return ME::DisconnectSeconds(MatchFacts::Given("disconnect_delay").value_or("")) * GAME_SPEED;
}
}

// MCH-002 v6 R7: an army is abandoned when its last player has left. With the disconnect army-control choice and an
// allied human still in, the allies take it over and it lives on; otherwise it is defeated at once. Every army is asked
// again at each leaving, so a taken-over army falls when its last ally leaves too
void MatchEnd::Left(uint8_t reason) {
	if (gs->GetLuaSimFrame() <= 0 || state.endingAt) return;   // before the start the lobby decides; a decided match stays
	const std::vector<int32_t> teams(state.inPlay.begin(), state.inPlay.end());
	for (const int32_t team : teams) {
		if (state.inPlay.count(team) == 0 || !Commanded(team, false) || Commanded(team, true) || skirmishAIHandler.HasSkirmishAIsInTeam(team)) continue;
		const std::vector<int32_t> played = AiApi::Teams();
		if (std::find(played.begin(), played.end(), team) != played.end()) continue;   // the computer already has it
		bool taken = false;
		if (Core::Relations::State::OutlivesItsPlayers(MatchOptionsApi::Text("army_control", ""))) {
			// recheck 01-019: any connected human ally, a defeated (spectating) one too, while its own army is not abandoned
			for (int p = 0; p < playerHandler.ActivePlayers() && !taken; ++p) {
				const CPlayer* c = playerHandler.Player(p);
				const int32_t t = c->team;
				if (t < 0 || t >= teamHandler.ActiveTeams() || skirmishAIHandler.HasSkirmishAIsInTeam(t)) continue;
				const bool defeated = c->Beaten();   // a lobby spectator never played: skipped
				if (c->spectator && !defeated) continue;
				taken = Core::Relations::State::TakesOver(team, t, c->active, teamHandler.AlliedTeams(team, t) && teamHandler.AlliedTeams(t, team), RelationsApi::IsDisconnected(t));
			}
		}
		if (taken) {
			RelationsApi::Disconnected(team);
			LOG("[MCH] army %d left: its allies take control, frame %d", team, gs->GetLuaSimFrame());
			Asked(*this).book.Return(team);   // clear a previous disconnect deadline
		} else {
			RelationsApi::Reconnected(team);   // the last human controlling this army left
			const int32_t wait = Core::MatchEnd::DepartureWait(reason, state.leaving.contains(team), DisconnectWait());
			Asked(*this).book.Leave(team, gs->GetLuaSimFrame(), wait);
			if (wait > 0) {
				LOG("[MCH] army %d left: out unless a player is back within %d steps, frame %d", team, wait, gs->GetLuaSimFrame());
			} else if (!state.inPlay.contains(team)) {
				LOG("[MCH] army %d left: defeated, frame %d", team, gs->GetLuaSimFrame());
			}
		}
	}
}

bool MatchEnd::AlliedVictory(int32_t team, bool on) {
	// MCH-002 v6 R3 / MCH-001 v2 R5: accepted while a victory is only proposed (turning it off
	// holds the victory back but keeps the proposal, DS-000179); ignored once the victory is confirmed, and while team_lock is on
	if (state.endingAt) {
		LOG("[M1] allied victory change ignored: the victory is confirmed");
		return false;
	}
	const bool locked = MatchOptionsApi::Yes("team_lock");
	if (locked) {
		LOG("[M1] allied victory change ignored: team_lock is on");
		return false;
	}
	return Asked(*this).book.SetAlliedVictory(team, on, locked);
}

// Lua's "^mch:([%a_]+):?(.*)$"
bool MatchEnd::Message(int32_t team, const std::string& msg) {
	size_t end = HEAD;
	while (end < msg.size() && (std::isalpha(static_cast<unsigned char>(msg[end])) != 0 || msg[end] == '_')) ++end;
	if (end == HEAD) return false;
	const std::string verb = msg.substr(HEAD, end - HEAD);
	const std::string rest = end < msg.size() && msg[end] == ':' ? msg.substr(end + 1) : msg.substr(end);
	Asked a(*this);
	if (verb != "allied_victory") return a.book.Message(team, verb, rest, gs->GetLuaSimFrame());
	AlliedVictory(team, rest == "1");
	return true;
}

void MatchEnd::RunPass(const std::string&, int f) {
	const Core::MatchOptions::Value allied = MatchOptionsApi::Get("allied_victory");
	for (const int32_t t : state.inPlay)
		if (RelationsApi::IsDisconnected(t) && Commanded(t, true)) RelationsApi::Reconnected(t);
	std::vector<int32_t> back;
	for (const auto& [t, at] : state.leaving) if (Commanded(t, true)) back.push_back(t);
	for (const int32_t t : back) Asked(*this).book.Return(t);   // 15-056: a player is back before the delay ran out
	Asked(*this).book.Frame(f, allied != Core::MatchOptions::Value::Bool(false));
}

int MatchEnd::PassCallIn(const std::string&, const std::string& callin, lua_State* L, int first) {
	if (callin == "Initialize") {
		UseValues(MatchFacts::Option("m1_fixture"), !MatchFacts::Design());
		UseKinds();
		Asked(*this).book.Begin(MatchOptionsApi::Text("victory_mode", "command"));
		return 0;
	}
	const std::string msg = luaL_checkstring(L, first);   // RecvLuaMsg(msg, player)
	if (msg.substr(0, HEAD) != "mch:") return 0;
	const MatchFacts::Sender from = MatchFacts::Player(luaL_checkint(L, first + 1));
	if (from.spectator || !Message(from.team, msg)) return 0;
	lua_pushboolean(L, true);
	return 1;
}

MatchEnd* Self(lua_State* L) {
	MatchEnd* r = CLuaHandle::GetHandleSynced(L) ? MatchEnd::Find() : nullptr;
	if (r == nullptr) luaL_error(L, "KT1.MatchEnd is off or not asked by synced code");
	return r;
}
int Int(lua_State* L, int i) { return luaL_checkint(L, i); }

int LValues(lua_State* L) {   // { check, confirm, end_delay, grace, keep, vote_window, ... } in steps: those given
	MatchEnd* r = Self(L);
	luaL_checktype(L, A1, LUA_TTABLE);
	ME::Values& v = r->state.values;
	const auto Give = [L](const char* key, auto& to) {
		lua_getfield(L, A1, key);
		if (lua_isnumber(L, -1)) to = static_cast<std::remove_reference_t<decltype(to)>>(lua_tofloat(L, -1));
		lua_pop(L, 1);
	};
	Give("check", v.check);
	Give("confirm", v.confirm);
	Give("end_delay", v.endDelay);
	Give("grace", v.grace);
	Give("keep", v.keep);
	Give("vote_window", v.voteWindow);
	Give("first_request_after", v.firstRequest);
	Give("requester_wait", v.requesterWait);
	Give("team_wait", v.teamWait);
	Give("unanimous_team_max", v.unanimousMax);
	Give("large_team_no_allowed", v.largeNo);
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
int LOwn(lua_State* L) {   // the game's own values ("values") or kinds ("kinds") again, after a fixture
	if (std::string(luaL_checkstring(L, A1)) == "kinds") Self(L)->UseKinds();
	else Self(L)->UseValues(MatchFacts::Option("m1_fixture"), !MatchFacts::Design());
	return 0;
}
int LReset(lua_State* L) { Asked(*Self(L)).book.Reset(); return 0; }
int Answer(lua_State* L, const char* why) {   // true, or false and why
	lua_pushboolean(L, why == nullptr);
	if (why != nullptr) lua_pushstring(L, why);
	return why == nullptr ? 1 : 2;   // DESIGN: the values pushed   // DESIGN: the values pushed
}
int LDraw(lua_State* L) { const int t = Int(L, A1); const bool on = lua_toboolean(L, A2); return Answer(L, Asked(*Self(L)).book.Draw(t, on, gs->GetLuaSimFrame())); }
int LRecall(lua_State* L) { const int t = Int(L, A1); return Answer(L, Asked(*Self(L)).book.RequestRecall(t, gs->GetLuaSimFrame())); }
int LVote(lua_State* L) { const int t = Int(L, A1); const bool yes = lua_toboolean(L, A2); return Answer(L, Asked(*Self(L)).book.Cast(t, yes, gs->GetLuaSimFrame())); }
int LResign(lua_State* L) {
	const int t = Int(L, A1);
	lua_pushboolean(L, Asked(*Self(L)).book.Resign(t));
	return 1;
}
int LAlliedVictory(lua_State* L) {   // (team, on) -> done
	lua_pushboolean(L, Self(L)->AlliedVictory(Int(L, A1), lua_toboolean(L, A2)));
	return 1;
}
int LRefusal(lua_State* L) {   // (team, f) -> why | nil
	const int t = Int(L, A1), f = Int(L, A2);
	const char* why = Asked(*Self(L)).book.Refusal(t, static_cast<float>(f));
	if (why != nullptr) lua_pushstring(L, why);
	else lua_pushnil(L);
	return 1;
}
int LDefeated(lua_State* L) {   // (team, f): a test reports a defeat again
	EngineWorld(*Self(L)).Defeated(Int(L, A1), Int(L, A2));
	return 0;
}
int LEndAt(lua_State* L) {   // (frame): a test makes the match end at that step; it is ending from now (MCH-006-E)
	Asked(*Self(L)).book.EndAt(Int(L, A1), gs->GetLuaSimFrame());
	return 0;
}
int LEvents(lua_State* L) {   // (from) -> { { kind =, frame =, who = team | set | nil }, ... } of the events after the first `from`
	const std::vector<Event>& all = Self(L)->events;
	lua_newtable(L);
	int n = 0;
	for (size_t i = static_cast<size_t>(luaL_optint(L, A1, 0)); i < all.size(); ++i) {
		lua_newtable(L);
		lua_pushstring(L, all[i].kind.c_str());
		lua_setfield(L, -2, "kind");
		lua_pushnumber(L, static_cast<float>(all[i].frame));
		lua_setfield(L, -2, "frame");
		if (!all[i].set.empty()) lua_pushstring(L, all[i].set.c_str());
		else if (all[i].who >= 0) lua_pushnumber(L, static_cast<float>(all[i].who));
		else lua_pushnil(L);
		lua_setfield(L, -2, "who");
		lua_rawseti(L, -2, ++n);
	}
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
	static constexpr luaL_Reg DOORS[] = {{"Values", LValues}, {"Kinds", LKinds}, {"Own", LOwn}, {"Reset", LReset},
		{"Draw", LDraw}, {"Recall", LRecall}, {"Vote", LVote}, {"Resign", LResign}, {"Refusal", LRefusal}, {"InPlay", LInPlay},
		{"State", LState}, {"Mode", LMode}, {"Test", LTest}, {"Human", LHuman},
		{"AlliedVictory", LAlliedVictory}, {"Defeated", LDefeated}, {"Events", LEvents}, {"EndAt", LEndAt}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace

namespace MatchEndApi {
bool Human(int32_t team) {
	return !Computer(team);
}
bool Computer(int32_t team) {
	std::optional<bool> human;
	if (const MatchEnd* r = MatchEnd::Find(); r != nullptr) {
		const auto o = r->state.human.find(team);
		if (o != r->state.human.end()) human = o->second;
	}
	return KT1::Core::MatchEnd::ComputerArmy(human, skirmishAIHandler.HasSkirmishAIsInTeam(team));
}
std::vector<int32_t> InPlay() {
	const MatchEnd* r = MatchEnd::Find();
	return r != nullptr ? std::vector<int32_t>(r->state.inPlay.begin(), r->state.inPlay.end()) : std::vector<int32_t>();
}
void Note(const char* kind, int32_t frame, int32_t who) {
	if (MatchEnd* r = MatchEnd::Find()) r->Note({kind, "", frame, who});
}
bool Ending() {
	const MatchEnd* r = MatchEnd::Find();
	return r != nullptr && r->state.endingAt.has_value();
}
void PlayerLeft(uint8_t reason) {
	if (MatchEnd* r = MatchEnd::Find()) r->Left(reason);
}
void Resigned(int32_t team) {
	if (MatchEnd* r = MatchEnd::Find(); r != nullptr && !r->state.endingAt) Asked(*r).book.Resign(team);
}
} // namespace MatchEndApi

// ORDER: 4770, with the rules called from their gadgets' call-ins
KT1_REGISTER_SYSTEM(MatchEnd, 4770, MatchEnd)

} // namespace KT1
