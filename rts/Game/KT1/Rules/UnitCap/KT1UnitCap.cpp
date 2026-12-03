/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitCap (MATCH M3). The hooks stay at the mch_cap and mch_score gadget layers.
// Check computes the shadow cap and score answers before the Lua hooks drive the world.

#include "UnitCapWorld.h"
#include "UnitCapApi.h"
#include "Game/KT1/Core/UnitCap/UnitCapSave.h"
#include "Game/KT1/Core/Registry/ArchiveDefaults.h"
#include "Game/GameSetup.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaSyncedRead.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Log/ILog.h"

#include <string>
#include <vector>

namespace KT1 {
namespace {

namespace UC = Core::UnitCap;
using N = Core::DetMath::LuaNumber;

constexpr const char* NAME = "UnitCap";

class UnitCap : public Rule {
public:
	UnitCap() : Rule({NAME, 2, true, "LuaRules/Gadgets/mch_cap.lua; mch_score.lua", false, true, false, Core::Registry::Persist::Saved}) {   // DESIGN: v2 drives the Lua hooks and saves state
		world.allyTeams = [](int32_t team) {
			std::vector<int32_t> g;
			if (!teamHandler.IsValidTeam(team)) return g;
			const int a = teamHandler.AllyTeam(team);
			for (int t = 0; t < teamHandler.ActiveTeams(); ++t) if (teamHandler.AllyTeam(t) == a) g.push_back(t);
			return g;
		};
		world.recount = [this](int32_t team) {
			int32_t n = 0;
			if (!teamHandler.IsValidTeam(team)) return n;
			for (const CUnit* u : unitHandler.GetUnitsByTeam(team))
				if (u != nullptr && !u->isDead && cap.IsCounted(u->unitDef->id)) ++n;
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
		}
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "RequiredArchiveVersion", LRequiredArchiveVersion);
		LuaPushRawNamedCFunc(L, "Start", LStart);
		LuaPushRawNamedCFunc(L, "Publish", LPublish);
		LuaPushRawNamedCFunc(L, "Frame", LFrame);
		LuaPushRawNamedCFunc(L, "ScoredDeath", LScoredDeath);
		LuaPushRawNamedCFunc(L, "SetStrictFixture", LSetStrictFixture);
		LuaPushRawNamedCFunc(L, "SetExemptFixture", LSetExemptFixture);
		LuaPushRawNamedCFunc(L, "LastRestore", LLastRestore);
		LuaPushRawNamedCFunc(L, "Exempt", LExempt);
		LuaPushRawNamedCFunc(L, "Created", LCreated);
		LuaPushRawNamedCFunc(L, "Destroyed", LDestroyed);
		LuaPushRawNamedCFunc(L, "Given", LGiven);
		LuaPushRawNamedCFunc(L, "Count", LCount);
		LuaPushRawNamedCFunc(L, "CapOf", LCapOf);
		LuaPushRawNamedCFunc(L, "AtCap", LAtCap);
		LuaPushRawNamedCFunc(L, "SetCap", LSetCap);
		LuaPushRawNamedCFunc(L, "Bypass", LBypass);
		LuaPushRawNamedCFunc(L, "Enforced", LEnforced);
		LuaPushRawNamedCFunc(L, "AllowCreation", LAllowCreation);
		LuaPushRawNamedCFunc(L, "AllowTransfer", LAllowTransfer);
		LuaPushRawNamedCFunc(L, "AllowCapture", LAllowCapture);
		LuaPushRawNamedCFunc(L, "AllowCaptureOrder", LAllowCaptureOrder);
		LuaPushRawNamedCFunc(L, "AllowSpawn", LAllowSpawn);
		LuaPushRawNamedCFunc(L, "NextRestore", LNextRestore);
		LuaPushRawNamedCFunc(L, "Restored", LRestored);
		LuaPushRawNamedCFunc(L, "OnDefeat", LOnDefeat);
		LuaPushRawNamedCFunc(L, "Tally", LTally);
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
	static int OptInt(lua_State* L, int i, int none) { return lua_isnumber(L, i) ? lua_toint(L, i) : none; }
	static void PushN(lua_State* L, N v) { lua_pushnumber(L, v); }   // +inf is math.huge

	static int LRequiredArchiveVersion(lua_State* L) {
		lua_pushnumber(L, Core::Registry::UNIT_CAP_REQUIRED_ARCHIVE_VERSION);
		return 1;
	}

	static int LStart(lua_State* L) {
		UnitCap* r = Self(L);
		if (r == nullptr || r->initialized) return 0;
		const bool hasCap = lua_isnumber(L, 1);
		r->cap.commonMode = lua_toboolean(L, 2) != 0;
		r->cap.strict = lua_toboolean(L, 3) != 0;
		r->cap.gaia = luaL_optint(L, 4, UC::NO_GAIA);
		std::vector<int32_t> teams;
		for (int t = 0; t < teamHandler.ActiveTeams(); ++t) teams.push_back(t);
		r->cap.Start(teams, hasCap, hasCap ? N(lua_tonumber(L, 1)) : N(0));
		for (const CUnit* u : unitHandler.GetActiveUnits()) r->cap.Created(u->id, u->unitDef->id, u->team);
		r->initialized = true;
		return 0;
	}
	static int LPublish(lua_State* L) {
		UnitCap* r = Self(L);
		if (r != nullptr) r->Publish();
		return 0;
	}
	static int LFrame(lua_State* L) {
		UnitCap* r = Self(L);
		if (r == nullptr || !r->On()) return 0;
		const int frame = luaL_checkint(L, 1);
		r->cap.Restores(r->world, frame,
			[](int p) { return unitHandler.GetUnit(p) != nullptr; },
			[](int p) { return unitHandler.GetUnit(p)->team; },
			[](int p, const UC::Wait& w) { UnitCapWorld::Restore(p, w); UnitCapWorld::WaitFlag(p, 0); });
		// The Lua cadence is Every(1/6), with the game speed chosen for this run.
		if (lua_toboolean(L, 2) != 0) r->Publish();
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
	static int LCreated(lua_State* L) { UnitCap* r = Self(L); if (r != nullptr) r->cap.Created(luaL_checkint(L, 1), luaL_checkint(L, 2), luaL_checkint(L, 3)); return 0; }
	static int LDestroyed(lua_State* L) { UnitCap* r = Self(L); if (r != nullptr) r->cap.Destroyed(luaL_checkint(L, 1)); return 0; }
	static int LGiven(lua_State* L) { UnitCap* r = Self(L); if (r != nullptr) r->cap.Given(luaL_checkint(L, 1), luaL_checkint(L, 2), luaL_checkint(L, 3)); return 0; }
	static int LCount(lua_State* L) {
		UnitCap* r = Self(L);
		if (r == nullptr) return 0;
		const int t = luaL_checkint(L, 1);
		const int32_t n = r->cap.Count(r->world, t);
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
	static int LEnforced(lua_State* L) { UnitCap* r = Self(L); if (r == nullptr) return 0; lua_pushboolean(L, r->cap.enforced); return 1; }

	static int LAllowCreation(lua_State* L) {
		UnitCap* r = Self(L);
		if (r == nullptr) return 0;
		const int def = luaL_checkint(L, 1);
		const int builder = OptInt(L, 2, -1);
		const int team = luaL_checkint(L, 3);
		const bool hasPos = lua_isnumber(L, 4);
		const N x = hasPos ? N(lua_tonumber(L, 4)) : N(0), y = N(luaL_optnumber(L, 5, 0)), z = N(luaL_optnumber(L, 6, 0));
		const auto a = r->cap.AllowCreation(r->world, def, builder, team, hasPos, x, y, z, OptInt(L, 7, 0), luaL_checkint(L, 8));
		r->Native("create", def, builder, a.allow, team);
		const int flag = a.flagWait ? 1 : (a.clearWait ? 0 : -1);
		r->Native("wait_flag", def, builder, N(flag), team);
		if (r->On() && flag >= 0) UnitCapWorld::WaitFlag(builder, flag);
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
	// The host still calls this from mch_cap's layer -30 AllowCommand. Resolve only single-unit captures.
	static int LAllowCaptureOrder(lua_State* L) {
		UnitCap* r = Self(L);
		if (r == nullptr || !r->On()) return 0;
		const int team = luaL_checkint(L, 1);
		const int command = luaL_checkint(L, 2);
		if (command != CMD_CAPTURE || !lua_istable(L, 3) || lua_objlen(L, 3) != 1) {
			lua_pushboolean(L, true);
			return 1;
		}

		const bool probe = lua_toboolean(L, 4) != 0;
		lua_rawgeti(L, 3, 1);
		const int def = lua_isnumber(L, -1) ? LuaSyncedRead::ReadUnitDefID(L, -1) : -1;
		const bool allowed = r->cap.AllowCapture(r->world, team, def);
		if (def >= 0 && probe) {
			LOG("[UCAP-CAPTURE-HOOK] team=%d target=%d def=%d allow=%d", team, lua_toint(L, -1), def, int(allowed));
		}
		lua_pop(L, 1);
		lua_pushboolean(L, allowed);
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
	bool AtCapNow(int team, int extra) { return cap.AtCap(world, team, extra); }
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

	// One producer at a time, so the gadget gives the orders before the producer is marked (as the Lua's loop).
	static int LNextRestore(lua_State* L) {
		UnitCap* r = Self(L);
		if (r == nullptr || r->SwitchMode() != Mode::Check) return 0;
		const int after = OptInt(L, 1, -1);
		if (after < 0) {
			r->restoreKeys.clear();
			for (const auto& [p, _] : r->cap.waiting) r->restoreKeys.push_back(p);
		}
		const auto first = std::upper_bound(r->restoreKeys.begin(), r->restoreKeys.end(), after);
		for (auto key = first; key != r->restoreKeys.end(); ++key) {
			const int32_t p = *key;
			const auto it = r->cap.waiting.find(p);
			if (it == r->cap.waiting.end()) continue;
			const CUnit* u = unitHandler.GetUnit(p);
			if (u == nullptr) { r->cap.waiting.erase(it); continue; }
			if (!it->second.restored && !r->cap.AtCap(r->world, u->team)) {
				const UC::Wait& w = it->second;
				r->Native("restore", p, 0, N(w.def));
				r->Native("restore_pos", p, 0, w.hasPos);
				if (w.hasPos) {
					r->Native("restore_x", p, 0, w.x);
					r->Native("restore_y", p, 0, w.y);
					r->Native("restore_z", p, 0, w.z);
					r->Native("restore_facing", p, 0, N(w.facing));
				}
				lua_pushnumber(L, p);
				lua_pushnumber(L, w.def);
				if (!w.hasPos) return 2;
				lua_pushnumber(L, w.x);
				lua_pushnumber(L, w.y);
				lua_pushnumber(L, w.z);
				lua_pushnumber(L, w.facing);
				return 6;
			}
		}
		return 0;
	}
	static int LRestored(lua_State* L) {
		UnitCap* r = Self(L);
		if (r == nullptr) return 0;
		r->cap.MarkRestored(luaL_checkint(L, 1), luaL_checkint(L, 2));
		return 0;
	}

	static int LOnDefeat(lua_State* L) {
		UnitCap* r = Self(L);
		if (r == nullptr) return 0;
		const int defeated = luaL_checkint(L, 1);
		luaL_checktype(L, 2, LUA_TTABLE);
		const std::string mode = luaL_checkstring(L, 3);
		std::vector<UC::Remaining> remaining;
		for (int i = 1;; ++i) {
			lua_rawgeti(L, 2, i);
			if (lua_isnil(L, -1)) { lua_pop(L, 1); break; }
			const int team = luaL_checkint(L, -1);
			lua_pop(L, 1);
			remaining.push_back({team, UnitCapWorld::LuaAllied(defeated, team) && UnitCapWorld::LuaAllied(team, defeated)});
		}
		const auto grants = r->cap.enforced && !r->cap.commonMode
			? UC::CapShare(mode, r->cap.CapOf(r->world, defeated), remaining) : std::map<int32_t, N>();
		lua_createtable(L, 0, static_cast<int>(grants.size()));
		for (const auto& [id, n] : grants) {
			r->Native("cap_share", defeated, id, n);
			r->SetCap(id, r->cap.CapOf(r->world, id) + n);
			lua_pushnumber(L, id);
			lua_pushnumber(L, n);
			lua_rawset(L, -3);
		}
		return 1;
	}
	void Score(int def, int team, int attacker, N progress) const {
		const UnitDef* ud = unitDefHandler->GetUnitDefByID(def);
		if (ud == nullptr) return;
		const bool hasAttacker = teamHandler.IsValidTeam(attacker);
		const auto cp = ud->customParams.find("command_unit");
		const bool command = cp != ud->customParams.end() && cp->second == "1";
		const auto adds = UC::Tally(N(ud->cost.metal), N(ud->cost.energy), command, team, hasAttacker,
			attacker, !UnitCapWorld::LuaAllied(attacker, team), progress);
		for (const auto& add : adds) {
			if (!teamHandler.IsValidTeam(add.team)) continue;
			const N total = UnitCapWorld::ScoreValue(add.team, add.key) + add.value;
			if (On()) UnitCapWorld::PublishTeam(add.team, add.key, total);
			else Native(add.key, add.team, def, total);
		}
	}
	static int LScoredDeath(lua_State* L) {
		UnitCap* r = Self(L);
		if (r != nullptr) {
			const CUnit* unit = unitHandler.GetUnit(luaL_checkint(L, 1));
			r->Score(luaL_checkint(L, 2), luaL_checkint(L, 3), OptInt(L, 4, -1), unit == nullptr ? N(1) : unit->buildProgress);
		}
		return 0;
	}
	static int LTally(lua_State* L) {
		UnitCap* r = Self(L);
		if (r != nullptr) r->Score(luaL_checkint(L, 1), luaL_checkint(L, 2), OptInt(L, 3, -1), N(luaL_optnumber(L, 4, 1)));
		return 0;
	}

	UC::Cap cap;
	UC::World world;
	std::vector<int32_t> restoreKeys;   // check-only snapshot, rebuilt for every GameFrame
	bool initialized = false;
};

} // namespace

namespace UnitCapApi {
bool AllowSpawn(int def, int team) { return UnitCap::NativeSpawn(def, team); }
bool AtCap(int team, int extra) {
	UnitCap* r = UnitCap::Live();
	return r != nullptr && r->AtCapNow(team, extra);
}
void Bypass(bool on) {
	if (UnitCap* r = UnitCap::Live()) r->SetBypass(on);
}
} // namespace UnitCapApi

KT1_REGISTER_SYSTEM(UnitCap, 3300, UnitCap)

} // namespace KT1
