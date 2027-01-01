/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitCap (MATCH M3): the unit cap and the army score's totals. Two H07 passes keep the places of mch_cap.lua ("Unit cap",
// layer -30) and mch_score.lua ("Army score", layer 0); Lua's Spring.CreateUnit asks AllowSpawn (LuaSyncedCtrl).
// Check computes the shadow cap and score answers before the Lua hooks drive the world.

#include <cstdlib>

#include "UnitCapWorld.h"
#include "UnitCapApi.h"
#include "Game/KT1/Host/OrderAsk.h"
#include "Game/KT1/Core/Orders/OrderEvents.h"
#include "Game/KT1/Core/UnitCap/UnitCapSave.h"
#include "Game/KT1/Core/VisionPoints/VisionPoints.h"
#include "Game/KT1/Core/Registry/ArchiveDefaults.h"
#include "Game/GameSetup.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/DisplayEvents.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "Game/KT1/Rules/MatchOptions/MatchOptionsApi.h"
#include "Game/KT1/Rules/MatchStats/MatchStatsApi.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaSyncedRead.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Log/ILog.h"

#include <algorithm>
#include <map>
#include <string>
#include <vector>

namespace KT1 {
namespace {

namespace UC = Core::UnitCap;
using N = Core::DetMath::LuaNumber;

constexpr const char* NAME = "UnitCap";
constexpr const char* CAP_PASS = "Unit cap";
constexpr const char* SCORE_PASS = "Army score";
constexpr double CAP_LAYER = -30, SCORE_LAYER = 0;   // KT1 lint: allow double,number-label,frame-literal the gadgets' layers
constexpr float ARMIES_DEFAULT = 15;                 // DESIGN: supported army count (mch_cap.lua)
constexpr float CAP_DEFAULT = 1000;                  // DESIGN: owner 2026-12-30
constexpr float SETTLE_S = 1;                        // DESIGN: a restored order has this long to start before the next is put back
constexpr int32_t RETRY_TICKS = 10;                  // PARITY:MCH-003-B an order held apart (a save of 1290 or older) retries every 10 original ticks
constexpr float PUBLISH_S = 1.0f / 6;                // DESIGN: the HUD's count and cap cadence
constexpr size_t ARG_3 = 2, ARG_4 = 3, ARG_5 = 4, ARG_6 = 5, ARG_7 = 6;   // DESIGN: the call-ins' arguments

class UnitCap : public Rule {
public:
	UnitCap() : Rule({NAME, 3, true, "LuaRules/Gadgets/mch_cap.lua; mch_score.lua", false, true, false, Core::Registry::Persist::Saved}) {   // DESIGN: v3 runs the gadgets' call-ins itself
		world.allyTeams = [](int32_t team) {
			std::vector<int32_t> g;
			if (!teamHandler.IsValidTeam(team)) return g;
			// 15-042: computers do not join the common human army, even on the same side.
			const auto& ais = gameSetup->GetAIStartingDataCont();
			const auto ai = [&ais](int t) { return std::any_of(ais.begin(), ais.end(), [t](const auto& bot) { return bot.team == t; }); };
			if (ai(team)) return std::vector<int32_t>{team};
			const int a = teamHandler.AllyTeam(team);
			for (int t = 0; t < teamHandler.ActiveTeams(); ++t) if (teamHandler.AllyTeam(t) == a && !ai(t)) g.push_back(t);
			return g;
		};
		world.recount = [this](int32_t team) {
			int32_t n = 0;
			if (!teamHandler.IsValidTeam(team)) return n;
			for (const CUnit* u : unitHandler.GetUnitsByTeam(team))
				if (u != nullptr && !u->isDead) n += cap.CostMilli(u->unitDef->id);
			return n;
		};
	}

	void Start() override {
		cap = UC::Cap();
		initialized = false;
		for (const UnitDef& ud : unitDefHandler->GetUnitDefsVec()) {
			if (ud.id <= 0) continue;
			const auto it = ud.customParams.find("cap_exempt");
			if (it != ud.customParams.end() && it->second == "1") cap.exempt.insert(ud.id);
			const auto cc = ud.customParams.find("cap_cost");   // PARITY:CapCost (15-092): the def's cap cost, 1 when absent
			if (cc != ud.customParams.end()) cap.SetCost(ud.id, N(std::atof(cc->second.c_str())));
		}
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "RequiredArchiveVersion", LRequiredArchiveVersion);
		LuaPushRawNamedCFunc(L, "Publish", LPublish);
		LuaPushRawNamedCFunc(L, "SetStrictFixture", LSetStrictFixture);
		LuaPushRawNamedCFunc(L, "SetExemptFixture", LSetExemptFixture);
		LuaPushRawNamedCFunc(L, "LastRestore", LLastRestore);
		LuaPushRawNamedCFunc(L, "Exempt", LExempt);
		LuaPushRawNamedCFunc(L, "Count", LCount);
		LuaPushRawNamedCFunc(L, "CapOf", LCapOf);
		LuaPushRawNamedCFunc(L, "AtCap", LAtCap);
		LuaPushRawNamedCFunc(L, "SetCap", LSetCap);
		LuaPushRawNamedCFunc(L, "Bypass", LBypass);
		LuaPushRawNamedCFunc(L, "Enforced", LEnforced);
		LuaPushRawNamedCFunc(L, "SupportedArmies", LSupportedArmies);
		LuaPushRawNamedCFunc(L, "AllowCreation", LAllowCreation);
		LuaPushRawNamedCFunc(L, "AllowTransfer", LAllowTransfer);
		LuaPushRawNamedCFunc(L, "AllowCapture", LAllowCapture);
		LuaPushRawNamedCFunc(L, "AllowSpawn", LAllowSpawn);
		LuaPushRawNamedCFunc(L, "OnDefeat", LOnDefeat);
		LuaPushRawNamedCFunc(L, "Tally", LTally);
	}

	void LuaPasses(std::vector<LuaPass>& out) const override {   // H07: the gadgets' own places
		if (!On()) return;
		if (!MatchFacts::SetupMenu())
			out.push_back({CAP_PASS, CAP_LAYER, {"Initialize", "UnitCreated", "UnitDestroyed", "UnitGiven", "AllowUnitCreation", "AllowUnitTransfer", "AllowCommand", "GameFrame"}});
		out.push_back({SCORE_PASS, SCORE_LAYER, {"UnitDestroyed"}});
	}
	void RunPass(const std::string&, int f) override { Frame(f, f % MatchFacts::Every(PUBLISH_S) == 0); }
	OrderAnswer PassAllow(const std::string&, const OrderAsk& ask) override { return ask.Id() == CMD_CAPTURE ? OrderAnswer::Ask : OrderAnswer::Nothing; }
	bool PassGone(const std::string& name, const UnitGone& gone) override {
		if (name == SCORE_PASS) return false;
		cap.Destroyed(gone.unit);
		return true;
	}
	int PassCallIn(const std::string& pass, const std::string& callin, lua_State* L, int first) override {
		const auto I = [L, first](size_t i) { return luaL_checkint(L, first + static_cast<int>(i)); };
		if (pass == SCORE_PASS) {
			const CUnit* u = unitHandler.GetUnit(I(0));
			if (u != nullptr && !u->countsAsLost) return 0;   // PARITY:MR3 reclaimed, upgraded or taken away: no loss, no kill
			const int killer = OptInt(L, first + static_cast<int>(ARG_6), -1);
			Score(I(1), I(ARG_3), u == nullptr ? killer : MatchStatsApi::KillerOf(*u, killer), u == nullptr ? N(1) : u->buildProgress);
		}
		else if (callin == "Initialize") Initialize();
		else if (callin == "UnitCreated") cap.Created(I(0), I(1), I(ARG_3));
		else if (callin == "UnitDestroyed") cap.Destroyed(I(0));
		else if (callin == "UnitGiven") cap.Given(I(0), I(1), I(ARG_3));
		else if (callin == "AllowUnitCreation") {
			Ask a;
			a.def = I(0);
			a.builder = OptInt(L, first + 1, -1);
			a.team = I(ARG_3);
			a.hasPos = lua_isnumber(L, first + static_cast<int>(ARG_4));
			a.x = N(luaL_optnumber(L, first + static_cast<int>(ARG_4), 0));
			a.y = N(luaL_optnumber(L, first + static_cast<int>(ARG_5), 0));
			a.z = N(luaL_optnumber(L, first + static_cast<int>(ARG_6), 0));
			a.facing = OptInt(L, first + static_cast<int>(ARG_7), 0);
			const auto answer = Creation(a, gs->GetLuaSimFrame());
			lua_pushboolean(L, answer.allow);
			if (answer.allow) return 1;
			lua_pushboolean(L, !answer.keep);   // drop: false keeps the builder's order in its queue
			return 2;   // KT1 lint: allow number-label allow and drop
		}
		else if (callin == "AllowUnitTransfer") {
			const bool allow = cap.AllowTransfer(world, I(1), I(ARG_4), I(ARG_3));
			if (!allow) {
				LOG("[MCH] transfer of unit %d to army %d refused: unit cap", I(0), I(ARG_4));
				DisplayEvents::Send(Core::Orders::TransferRefused{I(ARG_4)});
			}
			lua_pushboolean(L, allow);
			return 1;
		}
		else if (callin == "AllowCommand") {
			lua_pushboolean(L, I(ARG_4) != CMD_CAPTURE || CaptureOrder(L, I(ARG_3), first + static_cast<int>(ARG_5), MatchFacts::Option("kt1_unitcap_test") == "1"));
			return 1;
		}
		return 0;
	}
	// MCH-003 R6: a defeated army's cap goes to others (the match end tells it)
	void Defeated(int32_t team, const std::vector<int32_t>& left) {
		const std::string mode = MatchOptionsApi::Text("unit_cap_share", "allies");
		const std::map<int32_t, N> grants = Share(team, left, mode);
		if (grants.empty()) return;
		std::vector<std::string> parts;
		for (const auto& [id, n] : grants) parts.push_back("army " + std::to_string(id) + " +" + std::to_string(n));
		std::sort(parts.begin(), parts.end());
		std::string text;
		for (const std::string& p : parts) text += (text.empty() ? "" : ", ") + p;
		LOG("[MCH] cap share (%s) from army %d: %s", mode.c_str(), team, text.c_str());
	}

	uint32_t SaveVersion() const override { return UC::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { UC::Save(cap, initialized, out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		return version == UC::SAVE_VERSION &&
			UC::Load(cap, initialized, in, teamHandler.ActiveTeams(), unitHandler.MaxUnits(), unitDefHandler->NumUnitDefs());
	}

private:
	static UnitCap* Self(lua_State* L) {
		UnitCap* r = static_cast<UnitCap*>(Registry::Get().Find(NAME));
		return (r != nullptr && r->Enabled() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
	}
	void Native(const char* what, int a, int b, float v, int third = 0) const {
		if (SwitchMode() == Mode::Check) Check::Native(NAME, what, a, b, third, v);
	}
	bool On() const { return SwitchMode() == Mode::On; }
	static bool Fixture() {
		const auto& opts = CGameSetup::GetModOptions();
		const auto it = opts.find("mch_test");
		const auto proof = opts.find("kt1_unitcap_test");
		return (it != opts.end() && it->second == "cap") || (proof != opts.end() && proof->second == "1");
	}
	void SetCap(int team, N value) {
		cap.SetCap(world, team, value);
		if (On()) UnitCapWorld::PublishTeam(team, "mch_cap", value);
	}
	void Publish() {
		for (int t = 0; t < teamHandler.ActiveTeams(); ++t) {
			if (t == cap.gaia) continue;
			const N count = N(cap.Count(world, t));
			const N limit = cap.enforced ? cap.CapOf(world, t) : -1;
			if (On()) {
				UnitCapWorld::PublishTeam(t, "mch_count", count);
				UnitCapWorld::PublishTeam(t, "mch_cap", limit);
			} else {
				Native("count", t, 0, count);
				Native("cap", t, 0, limit);
			}
		}
	}
	struct Ask { int def = 0, builder = -1, team = 0, facing = 0; bool hasPos = false; N x = 0, y = 0, z = 0; };
	UC::Cap::CreateAnswer Creation(const Ask& q, int frame) {
		// REQ MCH-003 R3, BLD-004 v6 J: the order stays queued. A factory's too (bug-hunt 2): it lost its whole queue, and the one order of each
		// kind kept apart came back after a Stop. PARITY:faf-re CFactoryBuildTask.cpp: the task at the front waits and tries again
		const bool keep = q.builder >= 0 && UnitCapWorld::KeepsOrder(q.builder);
		const auto a = cap.AllowCreation(world, q.def, q.builder, q.team, q.hasPos, q.x, q.y, q.z, q.facing, frame, keep);
		Native("create", q.def, q.builder, a.allow, q.team);
		const bool flagged = keep && UnitCapWorld::WaitFlagOf(q.builder) == 1;
		const int flag = a.keep ? (flagged ? -1 : 1) : a.flagWait ? 1 : (a.clearWait || (a.allow && flagged && cap.Pending(q.builder) == 0) ? 0 : -1);
		Native("wait_flag", q.def, q.builder, N(flag), q.team);
		if (On() && flag >= 0) UnitCapWorld::WaitFlag(q.builder, flag);
		return a;
	}
	void Begin(bool hasCap, N value, bool common, bool strict, int32_t gaia) {
		if (initialized) return;
		cap.commonMode = common;
		cap.strict = strict;
		cap.gaia = gaia;
		std::vector<int32_t> teams;
		for (int t = 0; t < teamHandler.ActiveTeams(); ++t) teams.push_back(t);
		cap.Start(teams, hasCap, hasCap ? value : N(0));
		if (common && hasCap) {
			std::vector<int32_t> players;
			for (const auto& p : CGameSetup::GetPlayerStartingData()) if (!p.spectator) players.push_back(p.team);
			cap.MergePlayerCaps(world, players, value);
		}
		for (const CUnit* u : unitHandler.GetActiveUnits()) cap.Created(u->id, u->unitDef->id, u->team);
		initialized = true;
	}
	// MCH-003 R7, R8: the submitted setup value wins over the default and the development fixture
	void Initialize() {
		const bool hasCap = MatchFacts::Option("mch_uncapped") != "1";
		const N none = MatchFacts::ToNumber(MatchFacts::Option("mch_unit_cap_default")).value_or(CAP_DEFAULT);
		const N value = MatchOptionsApi::Given("unit_cap") ? MatchOptionsApi::Number("unit_cap", none) : none;
		const bool common = MatchOptionsApi::Text("army_control", "") == "common";
		Begin(hasCap, value, common, MatchFacts::Option("mch_spawn_free") != "1", teamHandler.GaiaTeamID());
		if (hasCap) LOG("[MCH] unit cap %d per army (%s)", static_cast<int>(value), common ? "common: one cap for the team" : "per army");
		Publish();
	}
	void Frame(int frame, bool publish) {
		if (!On()) return;
		cap.Restores(world, frame, MatchFacts::Every(SETTLE_S),
			[](int p) { return unitHandler.GetUnit(p) != nullptr; },
			[](int p) { return unitHandler.GetUnit(p)->team; },
			[this](int p, const UC::Wait& w) { const int more = cap.Pending(p) - 1; UnitCapWorld::Restore(p, w); UnitCapWorld::WaitFlag(p, more > 0 ? 1 : 0); },
			RETRY_TICKS * MatchFacts::FramesPerTick());
		if (publish) Publish();
	}
	// only single-unit captures are asked; `at`: the parameters
	bool CaptureOrder(lua_State* L, int team, int at, bool probe) {
		if (!lua_istable(L, at) || lua_objlen(L, at) != 1) return true;
		lua_rawgeti(L, at, 1);
		const int def = lua_isnumber(L, -1) ? LuaSyncedRead::ReadUnitDefID(L, -1) : -1;
		const bool allowed = cap.AllowCapture(world, team, def);
		if (def >= 0 && probe) LOG("[UCAP-CAPTURE-HOOK] team=%d target=%d def=%d allow=%d", team, lua_toint(L, -1), def, int(allowed));
		lua_pop(L, 1);
		return allowed;
	}
	std::map<int32_t, N> Share(int32_t defeated, const std::vector<int32_t>& left, const std::string& mode) {
		std::vector<UC::Remaining> remaining;
		for (const int32_t t : left) remaining.push_back({t, UnitCapWorld::LuaAllied(defeated, t) && UnitCapWorld::LuaAllied(t, defeated)});
		const auto grants = cap.enforced && !cap.commonMode ? UC::CapShare(mode, cap.CapOf(world, defeated), remaining) : std::map<int32_t, N>();
		for (const auto& [id, n] : grants) {
			Native("cap_share", defeated, id, n);
			SetCap(id, cap.CapOf(world, id) + n);
		}
		return grants;
	}
	static int OptInt(lua_State* L, int i, int none) { return lua_isnumber(L, i) ? lua_toint(L, i) : none; }
	static void PushN(lua_State* L, N v) { lua_pushnumber(L, v); }   // +inf is math.huge

	static int LRequiredArchiveVersion(lua_State* L) {
		lua_pushnumber(L, Core::Registry::UNIT_CAP_REQUIRED_ARCHIVE_VERSION);
		return 1;
	}

	static int LPublish(lua_State* L) {
		UnitCap* r = Self(L);
		if (r != nullptr) r->Publish();
		return 0;
	}
	static int LSetStrictFixture(lua_State* L) {
		UnitCap* r = Self(L);
		if (r != nullptr && Fixture()) r->cap.strict = lua_toboolean(L, 1) != 0;
		return 0;
	}
	static int LSetExemptFixture(lua_State* L) {
		UnitCap* r = Self(L);
		if (r != nullptr && Fixture()) {
			const int def = luaL_checkint(L, 1);
			if (lua_toboolean(L, 2) != 0) r->cap.exempt.insert(def);
			else r->cap.exempt.erase(def);
		}
		return 0;
	}
	static int LLastRestore(lua_State* L) {
		UnitCap* r = Self(L);
		if (r == nullptr || r->cap.lastRestoreUnit < 0) return 0;
		lua_pushnumber(L, r->cap.lastRestoreUnit);
		lua_pushnumber(L, r->cap.lastRestoreFrame);
		return 2;   // two results: producer and frame
	}
	static int LExempt(lua_State* L) { UnitCap* r = Self(L); if (r == nullptr) return 0; lua_pushboolean(L, !r->cap.IsCounted(luaL_checkint(L, 1))); return 1; }
	static int LCount(lua_State* L) {
		UnitCap* r = Self(L);
		if (r == nullptr) return 0;
		const int t = luaL_checkint(L, 1);
		const N n = r->cap.Count(r->world, t);   // 15-092: the cap cost total (GetArmyUnitCostTotal)
		lua_pushnumber(L, n);
		return 1;
	}
	static int LCapOf(lua_State* L) {
		UnitCap* r = Self(L);
		if (r == nullptr) return 0;
		const int t = luaL_checkint(L, 1);
		const N c = r->cap.CapOf(r->world, t);
		PushN(L, c);
		return 1;
	}
	static int LAtCap(lua_State* L) {
		UnitCap* r = Self(L);
		if (r == nullptr) return 0;
		const int team = luaL_checkint(L, 1), extra = OptInt(L, 2, 0);
		const bool atCap = r->cap.AtCap(r->world, team, extra);
		r->Native("atcap", team, extra, atCap);
		lua_pushboolean(L, atCap);
		return 1;
	}
	static int LSetCap(lua_State* L) { UnitCap* r = Self(L); if (r != nullptr) r->SetCap(luaL_checkint(L, 1), N(luaL_checknumber(L, 2))); return 0; }
	static int LBypass(lua_State* L) { UnitCap* r = Self(L); if (r != nullptr) r->cap.bypass = lua_toboolean(L, 1) != 0; return 0; }
	// MCH-003 v4 L: the supported army count, mod option mch_unit_cap_armies (a reading only: no army's cap depends on it)
	static int LSupportedArmies(lua_State* L) {
		lua_pushnumber(L, MatchFacts::ToNumber(MatchFacts::Option("mch_unit_cap_armies")).value_or(ARMIES_DEFAULT));
		return 1;
	}
	static int LEnforced(lua_State* L) { UnitCap* r = Self(L); if (r == nullptr) return 0; lua_pushboolean(L, r->cap.enforced); return 1; }

	static int LAllowCreation(lua_State* L) {
		UnitCap* r = Self(L);
		if (r == nullptr) return 0;
		Ask q;
		q.def = luaL_checkint(L, 1);
		q.builder = OptInt(L, 2, -1);
		q.team = luaL_checkint(L, 3);
		q.hasPos = lua_isnumber(L, 4);
		q.x = N(luaL_optnumber(L, 4, 0));
		q.y = N(luaL_optnumber(L, 5, 0));
		q.z = N(luaL_optnumber(L, 6, 0));
		q.facing = OptInt(L, 7, 0);
		const auto a = r->Creation(q, luaL_checkint(L, 8));
		lua_pushboolean(L, a.allow);
		if (a.flagWait) lua_pushnumber(L, 1);
		else if (a.clearWait) lua_pushnumber(L, 0);
		else lua_pushnil(L);
		return 2;
	}
	static int LAllowTransfer(lua_State* L) {
		UnitCap* r = Self(L);
		if (r == nullptr) return 0;
		const int def = luaL_checkint(L, 1), team = luaL_checkint(L, 2);
		const bool v = r->cap.AllowTransfer(r->world, def, team);
		r->Native("transfer", def, team, v ? 1.0f : 0.0f);
		lua_pushboolean(L, v);
		return 1;
	}
	static int LAllowCapture(lua_State* L) {
		UnitCap* r = Self(L);
		if (r == nullptr) return 0;
		const int team = luaL_checkint(L, 1), def = OptInt(L, 2, -1);
		const bool v = r->cap.AllowCapture(r->world, team, def);
		r->Native("capture", team, def, v ? 1.0f : 0.0f);
		lua_pushboolean(L, v);
		return 1;
	}
public:
	static bool NativeSpawn(int def, int team) {
		UnitCap* r = static_cast<UnitCap*>(Registry::Get().Find("UnitCap"));
		if (r == nullptr || r->SwitchMode() != Mode::On || !r->initialized || r->cap.AllowSpawn(r->world, def, team)) return true;
		const UnitDef* ud = unitDefHandler->GetUnitDefByID(def);
		LOG("[MCH] script spawn of %s refused: army %d is at its unit cap", ud != nullptr ? ud->name.c_str() : "?", team);
		return false;
	}
	static UnitCap* Live() {
		UnitCap* r = static_cast<UnitCap*>(Registry::Get().Find("UnitCap"));
		return r != nullptr && r->SwitchMode() == Mode::On && r->initialized ? r : nullptr;
	}
	bool FitsTransferNow(int from, int to, const std::vector<int32_t>& defs) { return cap.FitsTransfer(world, from, to, defs); }
	bool UseNow(int team, float& used, float& limit) const { return cap.Use(world, team, used, limit); }
	bool AtCapNow(int team, int extra) { return cap.AtCap(world, team, extra); }
	bool AllowNow(int def, int team) { return cap.AllowTransfer(world, def, team); }
	void SetBypass(bool on) { cap.bypass = on; }

private:
	static int LAllowSpawn(lua_State* L) {
		UnitCap* r = Self(L);
		if (r == nullptr) return 0;
		const int def = OptInt(L, 1, -1), team = luaL_checkint(L, 2);
		const bool v = r->cap.AllowSpawn(r->world, def, team);
		r->Native("spawn", def, team, v ? 1.0f : 0.0f);
		lua_pushboolean(L, v);
		return 1;
	}

	static int LOnDefeat(lua_State* L) {   // (team, { teams left }, mode) -> { [team] = added }
		UnitCap* r = Self(L);
		if (r == nullptr) return 0;
		luaL_checktype(L, 2, LUA_TTABLE);
		std::vector<int32_t> left;
		for (int i = 1; i <= static_cast<int>(lua_objlen(L, 2)); ++i) {
			lua_rawgeti(L, 2, i);
			left.push_back(luaL_checkint(L, -1));
			lua_pop(L, 1);
		}
		const auto grants = r->Share(luaL_checkint(L, 1), left, luaL_checkstring(L, 3));
		lua_createtable(L, 0, static_cast<int>(grants.size()));
		for (const auto& [id, n] : grants) {
			lua_pushnumber(L, id);
			lua_pushnumber(L, n);
			lua_rawset(L, -3);
		}
		return 1;
	}
	void Score(int def, int team, int attacker, N progress) const {
		const UnitDef* ud = unitDefHandler->GetUnitDefByID(def);
		if (ud == nullptr || (On() && ud->name == Core::VisionPoints::MARKER)) return;
		const bool hasAttacker = teamHandler.IsValidTeam(attacker);
		const auto cp = ud->customParams.find("command_unit");
		const bool command = cp != ud->customParams.end() && cp->second == "1";
		const auto adds = UC::Tally(N(ud->cost.metal), N(ud->cost.energy), command, team, hasAttacker,
			attacker, !UnitCapWorld::LuaAllied(attacker, team), progress);
		for (const auto& add : adds) {
			if (!teamHandler.IsValidTeam(add.team) || (On() && UnitCapWorld::ScoreClosed(add.team))) continue;
			const N total = UnitCapWorld::ScoreValue(add.team, add.key) + add.value;
			if (On()) UnitCapWorld::PublishTeam(add.team, add.key, total);
			else Native(add.key, add.team, def, total);
		}
	}
	static int LTally(lua_State* L) {
		UnitCap* r = Self(L);
		if (r != nullptr) r->Score(luaL_checkint(L, 1), luaL_checkint(L, 2), OptInt(L, 3, -1), N(luaL_optnumber(L, 4, 1)));
		return 0;
	}

	UC::Cap cap;
	UC::World world;
	bool initialized = false;
};

} // namespace

namespace UnitCapApi {
void Defeated(int32_t team, const std::vector<int32_t>& left) {
	if (UnitCap* r = UnitCap::Live()) r->Defeated(team, left);
}
bool AllowSpawn(int def, int team) { return UnitCap::NativeSpawn(def, team); }
bool AllowBuild(int def, int team) {
	UnitCap* r = UnitCap::Live();
	return r == nullptr || r->AllowNow(def, team);
}
bool FitsTransfer(int from, int to, const std::vector<int32_t>& defs) {
	UnitCap* r = UnitCap::Live();
	return r == nullptr || r->FitsTransferNow(from, to, defs);
}
void TransferRefused(int to) { DisplayEvents::Send(Core::Orders::TransferRefused{to}); }
bool AtCap(int team, int extra) {
	UnitCap* r = UnitCap::Live();
	return r != nullptr && r->AtCapNow(team, extra);
}
void Bypass(bool on) {
	if (UnitCap* r = UnitCap::Live()) r->SetBypass(on);
}
bool Use(int team, float& used, float& limit) {
	const UnitCap* r = UnitCap::Live();
	return r != nullptr && r->UseNow(team, used, limit);
}

} // namespace UnitCapApi

KT1_REGISTER_SYSTEM(UnitCap, 3300, UnitCap)

} // namespace KT1
