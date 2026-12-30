/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Relations: its three passes among the Lua gadgets (H07), at the places of mch_alliance.lua, mch_defeat.lua and mch_pings.lua.
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cstring>
#include <charconv>

#include "ExternalAI/SkirmishAIHandler.h"
#include "Game/KT1/Host/OrderAsk.h"
#include "Game/KT1/Host/PingInbox.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "Game/KT1/Rules/Common/PortLeavesTest.h"
#include "Game/KT1/Rules/MatchEnd/MatchEndApi.h"
#include "Game/KT1/Rules/MatchOptions/MatchOptionsApi.h"
#include "Game/KT1/Rules/Relations/RelationsApi.h"
#include "Game/KT1/Rules/Relations/RelationsRule.h"
#include "Game/Players/Player.h"
#include "Game/Players/PlayerHandler.h"
#include "Lua/LuaRulesParams.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "System/Log/ILog.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"

namespace KT1 {

namespace {

constexpr const char* ALLIANCE = "Alliances and sharing";
constexpr const char* DEFEAT = "Defeat share";
constexpr const char* PINGS = "Pings and markers";
constexpr double ALLIANCE_LAYER = 1100, DEFEAT_LAYER = 10, PINGS_LAYER = 1110;   // KT1 lint: allow double,number-label the gadgets' layers
constexpr size_t HEAD = 4;                       // DESIGN: a message's prefix
constexpr float WATCH_S = 0.5f;                  // DESIGN: how often the alliances are looked at
constexpr float PING_S = 1;                      // REQ: relations-chat-pings-setup.md part 3 (one ping per army per second)
constexpr float MERGE_S = 8, MERGE_ELMOS = 80;   // REQ: POSITIONAL_SOUND: launches within 8 s and 10 map units are one ping
constexpr int32_t MARKERS = 15;                  // REQ: relations-chat-pings-setup.md part 3 (15 per army)
constexpr int32_t NAME_MAX_CHARS = 40;           // PLACEHOLDER (DESIGN): marker name length
constexpr float GIFT_SHARE = 0.5f;               // DESIGN: mch_alliance.lua's fallback
constexpr float SHARE_DELAY_S = 6;               // DESIGN: match_times.toml's value, where the table is missing

std::string GiftMode() { return MatchOptionsApi::Text("gift_units", "all"); }
bool testDone = false;                           // test only: the 15-006 self-test ran

} // namespace

// test only (mod option kt1_portleavestest "15-006"): lobby teammates break their alliance while teams are unlocked, and
// cannot while locked; the alliance is put back after, so the match goes on as set up
void Relations::BreakTest() {
	if (testDone || gs->frameNum <= 0 || !PortLeaves::Wanted("15-006")) return;
	testDone = true;
	int32_t a = -1, b = -1;
	const std::vector<int32_t> teams = Teams();
	for (const int32_t x : teams)
		for (const int32_t y : teams)
			if (a < 0 && x < y && Allied(x, y)) { a = x; b = y; }
	if (a < 0) { LOG("[PL15] 15-006 break alliance FAIL (no lobby teammates)"); return; }
	const bool wasLocked = state.locked;
	bool done = false;
	state.locked = true;
	const char* why = Break(a, b, done);
	const bool lockHolds = !done && why != nullptr && std::strcmp(why, "teams are locked") == 0 && Allied(a, b);
	state.locked = false;
	const auto savedFocus = state.focus;
	state.focus[a] = b;
	state.focus[b] = a;
	Break(a, b, done);
	const bool broke = done && !state.focus.contains(a) && !state.focus.contains(b) && !Allied(a, b) && !Allied(b, a) && !teamHandler.AlliedTeams(a, b) && !teamHandler.AlliedTeams(b, a);
	teamHandler.SetAlly(teamHandler.AllyTeam(a), teamHandler.AllyTeam(b), true);
	teamHandler.SetAlly(teamHandler.AllyTeam(b), teamHandler.AllyTeam(a), true);
	state.focus = savedFocus;
	CPlayer::UpdateControlledTeams();
	state.locked = wasLocked;
	LOG("[PL15] 15-006 break alliance %s", lockHolds && broke ? "ok" : "FAIL");
}

namespace {

} // namespace

void Relations::LuaPasses(std::vector<LuaPass>& out) const {
	if (!MatchFacts::SetupMenu()) {
		out.push_back({ALLIANCE, ALLIANCE_LAYER, {"Initialize", "GameFrame", "AllowCommand", "RecvLuaMsg"}});
		out.push_back({DEFEAT, DEFEAT_LAYER, {"Initialize", "GameFrame"}});
	}
	out.push_back({PINGS, PINGS_LAYER, {"Initialize", "GameFrame", "TeamDied", "RecvLuaMsg"}});
}

void Relations::FindWalls() {   // REQ CMD-013 R6's walls
	walls.clear();
	for (int id = 1; id <= static_cast<int>(unitDefHandler->NumUnitDefs()); ++id) {
		const UnitDef* ud = unitDefHandler->GetUnitDefByID(id);
		if (ud == nullptr) continue;
		const auto code = ud->customParams.find("eco_code");
		if (MatchFacts::Wall(ud->name, code != ud->customParams.end() ? code->second : std::string())) walls.push_back(id);
	}
}

void Relations::OwnValues() {   // the game's own (the state keeps them)
	const auto times = MatchFacts::Table("gamedata/match_times");
	const Data::Node* t = times ? &*times : nullptr;
	const auto roster = MatchFacts::Design() ? std::nullopt : MatchFacts::Table("gamedata/mch_recall_roster");
	const float design = MatchFacts::Number(MatchFacts::At(t, "timing"), "share_delay", SHARE_DELAY_S);
	state.values.giftShare = MatchFacts::Number(MatchFacts::At(t, "alliance"), "gift_share", GIFT_SHARE);
	state.values.shareDelay = MatchFacts::Number(roster ? &*roster : nullptr, "share_delay", design) * static_cast<float>(GAME_SPEED);
	state.values.pingRate = MatchFacts::Every(PING_S);
	state.values.launchMerge = MatchFacts::Every(MERGE_S);
	state.values.mergeElmos = MERGE_ELMOS;
	state.values.markerCap = MARKERS;
	state.values.nameMax = NAME_MAX_CHARS;
}

void Relations::Open() {   // mch_alliance.lua's Initialize
	const bool lock = MatchOptionsApi::Yes("team_lock"), on = MatchOptionsApi::Yes("overflow_default");
	OwnValues();
	state.locked = lock;
	state.control = MatchOptionsApi::Text("army_control", "separate");
	state.enforce = MatchOptionsApi::Given("team_lock") && lock;   // engine alliance changes are undone only when asked for
	for (const int32_t t : Teams()) {
		state.overflow[t] = on;
		Doors::TeamParam(t, "mch_overflow", on ? 1.0f : 0.0f);
	}
	Doors::GameParam("mch_gift_units", GiftMode());
	Doors::GameParam("mch_army_control", state.control);
	Doors::GameParam("mch_team_lock", lock ? 1.0f : 0.0f);
	Begin();
	Civilians();
	CPlayer::UpdateControlledTeams();   // union: the allies command one another from the start
}

void Relations::Civilians() {   // 15-012: a start script's civilian armies; 15-025: neutral to the others when the option says so
	const auto teams = Teams();
	std::vector<int32_t> civil;
	for (const int32_t t : teams) {
		const auto& keys = teamHandler.Team(t)->GetAllValues();
		const auto it = keys.find("civilian");
		const bool c = it != keys.end() && Core::Relations::CivilianKey(it->second);
		if (c) civil.push_back(t);
		if (c) Doors::TeamParam(t, "mch_civilian", 1.0f, Doors::PUBLIC);   // read by MatchEnd and IntelCoverage
	}
	if (!Core::Relations::CivilianNeutral(MatchOptionsApi::Text("civilian_alliance", "hostile"))) return;
	for (const int32_t c : civil)
		for (const int32_t o : teams)   // 15-003, 15-025: neutral civilian armies are also neutral to one another
			if (c != o && !teamHandler.AlliedTeams(c, o)) state.SetNeutral(c, o, true);
}

bool Relations::Neutral(int32_t a, int32_t b) const { return state.Neutral(a, b); }

void Relations::RunPass(const std::string& pass, int f) {
	if (pass == ALLIANCE) {
		Enforce();
		BreakTest();
		Arrivals(f, GiftMode());
	} else if (pass == DEFEAT) {
		const size_t before = handed.size();
		Handovers(f);
		for (size_t i = before; i < handed.size(); ++i)
			MatchEndApi::Note("share", static_cast<int32_t>(handed[i].values[2]), static_cast<int32_t>(handed[i].values[0]));   // DESIGN: team, to, frame, n
	} else if (f % MatchFacts::Every(WATCH_S) == 0) {
		Watch();
	}
}

// R7: no capture of an ally's unit; unit, def, team, command, parameters
bool Relations::AllowOrder(lua_State* L, int first) const {
	constexpr int TEAM = 2, COMMAND = 3, PARAMS = 4;   // DESIGN: the call-in's arguments
	if (luaL_checkint(L, first + COMMAND) != CMD_CAPTURE || !lua_istable(L, first + PARAMS) || lua_objlen(L, first + PARAMS) != 1) return true;
	lua_rawgeti(L, first + PARAMS, 1);
	const CUnit* u = lua_isnumber(L, -1) ? Doors::Unit(lua_toint(L, -1)) : nullptr;
	lua_pop(L, 1);
	const int32_t team = luaL_checkint(L, first + TEAM);
	return u == nullptr || u->team == team || !Allied(team, u->team);
}

OrderAnswer Relations::PassAllow(const std::string&, const OrderAsk& ask) {
	return ask.Id() == CMD_CAPTURE ? OrderAnswer::Ask : OrderAnswer::Nothing;
}

// 02-089: "unm:<unit>:<name>" names a unit of the sender's army, for its side to read; an empty name takes it away
static void NameUnit(int32_t team, const std::string& msg) {
	const size_t at = msg.find(':', HEAD);
	if (at == std::string::npos) return;
	int32_t id = -1;
	const auto end = msg.data() + at;
	const auto parsed = std::from_chars(msg.data() + HEAD, end, id);
	if (parsed.ec != std::errc{} || parsed.ptr != end || id < 0) return;
	CUnit* u = Doors::Unit(id);
	if (u == nullptr || u->team != team) return;
	LuaRulesParams::Param& p = u->modParams["kt1_name"];   // as Spring.SetUnitRulesParam writes it, { allied = true }
	p.los = LuaRulesParams::RULESPARAMLOS_ALLIED;
	p.value.emplace<std::string>(Core::Relations::CleanName(msg.substr(at + 1), NAME_MAX_CHARS, false));
}

void RelationsApi::NameCommander(CUnit& unit) {
	const int leader = teamHandler.Team(unit.team)->GetLeader();
	if (leader < 0 || !playerHandler.IsValidPlayer(leader)) return;
	const auto name = Core::Relations::CommanderName(playerHandler.Player(leader)->name, !skirmishAIHandler.GetSkirmishAIsInTeam(unit.team).empty(), NAME_MAX_CHARS);
	if (!name) return;
	LuaRulesParams::Param& p = unit.modParams["kt1_name"];
	p.los = LuaRulesParams::RULESPARAMLOS_ALLIED | LuaRulesParams::RULESPARAMLOS_INLOS;
	p.value.emplace<std::string>(*name);
}

int Relations::PassCallIn(const std::string& pass, const std::string& callin, lua_State* L, int first) {
	if (callin == "Initialize") {
		if (pass == ALLIANCE) Open();
		else if (pass == PINGS) {
			OwnValues();
			Watch();
		}
		return 0;
	}
	if (callin == "AllowCommand") {
		lua_pushboolean(L, AllowOrder(L, first));
		return 1;
	}
	if (callin == "TeamDied") {
		OwnerDefeated(luaL_checkint(L, first));
		return 0;
	}
	const std::string msg = luaL_checkstring(L, first), head = msg.substr(0, HEAD);   // RecvLuaMsg(msg, player)
	const bool mine = pass == ALLIANCE ? head == "mch:" : head == "png:" || head == "mrk:" || head == "unm:";
	if (!mine) return 0;
	const MatchFacts::Sender from = MatchFacts::Player(luaL_checkint(L, first + 1));
	if (head == "unm:") {
		if (!from.spectator) NameUnit(from.team, msg);
		lua_pushboolean(L, true);
		return 1;
	}
	const bool taken = !from.spectator && Message(from.team, msg, GiftMode());   // PING-GUARD: a spectator's goes nowhere
	if (pass == ALLIANCE && !taken) return 0;
	lua_pushboolean(L, true);
	return 1;
}

// what the interface hears of, at once
void Relations::Tell(const Doors::Note& n) {
	using PingInbox::Note;
	constexpr size_t KEPT = 256;                     // DESIGN: the notes the tests may read
	Note note;
	note.team = static_cast<int32_t>(n.values[0]);
	if (n.kind == "ping") {
		note.kind = n.text;
		note.x = n.values[1];
		note.z = n.values[2];                        // DESIGN: team, x, z, optional recipient
		if (n.values.size() > 3) note.recipient = static_cast<int32_t>(n.values[3]);
	} else if (n.kind == "marker") {
		const size_t at = n.text.find(':');
		note.what = Note::What::Marker;
		note.kind = n.text.substr(0, at);
		note.text = n.text.substr(at + 1);
		note.id = static_cast<int32_t>(n.values[1]);
		note.x = n.values[2];                        // DESIGN: team, id, x, z
		note.z = n.values[3];                        // DESIGN: team, id, x, z
	} else {
		note.what = Note::What::Refused;
		note.text = n.text;
	}
	PingInbox::Put(std::move(note));
	if (notes.size() < KEPT) notes.push_back(n);
}

void RelationsApi::Abandoned(int32_t team, int32_t f) {
	Relations* r = Relations::Find();
	if (r == nullptr) return;
	const auto same = MatchFacts::Given("disconnect_same");
	const std::string how = (same == "1" || same == "true") ? MatchOptionsApi::Text("share_on_defeat", "share")
		: MatchOptionsApi::Text("disconnect_share", "keep");
	const auto recall = MatchFacts::Given("disconnect_recall");
	r->Abandon(team, f, how, recall == "2" ? "delayed" :
		(recall == "1" || recall == "true") ? "recall" : MatchOptionsApi::Text("disconnect_command", "keep"));
}

bool RelationsApi::WaitingToShare(int32_t team) {
	const Relations* r = Relations::Find();
	return r != nullptr && (r->state.shared.contains(team) || r->state.queued.contains(team));
}

void RelationsApi::Removing(int32_t team) {
	if (Relations* r = Relations::Find()) r->Removing(team);
}

void RelationsApi::Reconnected(int32_t team) {
	Relations* r = Relations::Find();
	if (r == nullptr || !r->state.disconnected.erase(team)) return;
	Doors::TeamParam(team, "mch_disconnected", 0.0f, Doors::PUBLIC);
	CPlayer::UpdateControlledTeams();
}

void RelationsApi::Disconnected(int32_t team) {
	Relations* r = Relations::Find();
	if (r == nullptr) return;
	r->state.disconnected.insert(team);
	Doors::TeamParam(team, "mch_disconnected", 1.0f, Doors::PUBLIC);   // 15-084: the allies' HUD offers take control
	CPlayer::UpdateControlledTeams();   // recheck 01-019: the hand-over is real control, not only a focus flag
}

bool RelationsApi::IsDisconnected(int32_t team) {
	const Relations* r = Relations::Find();
	return r != nullptr && r->state.disconnected.count(team) > 0;
}

bool RelationsApi::Controls(int32_t team, int32_t owner) {
	const Relations* r = Relations::Find();
	if (r == nullptr || team == owner || !Relations::Allied(team, owner) || !r->state.Commands(team, owner)) return false;
	if (r->state.control != "union" || !teamHandler.Team(team)->isDead) return true;
	bool human = false;
	for (int32_t t = 0; t < teamHandler.ActiveTeams() && !human; ++t)
		human = t != team && t != teamHandler.GaiaTeamID() && Relations::Allied(team, t) && !teamHandler.Team(t)->isDead && MatchEndApi::Human(t);
	return Core::Relations::State::KeepsCommand(true, human);
}

void RelationsApi::Defeated(int32_t team, int32_t f) {
	if (Relations* r = Relations::Find()) r->Defeated(team, f, MatchOptionsApi::Text("share_on_defeat", "keep"));
}

} // namespace KT1
