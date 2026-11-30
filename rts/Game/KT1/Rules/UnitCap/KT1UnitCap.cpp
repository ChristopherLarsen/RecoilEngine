/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: UnitCap (version 1). The unit cap and the army score totals (LUA-FREE S27 M3; game-build
// docs/engine/families/MATCH.md, docs/engine/rules/unitcap.md).
//
// Replaces:   LuaRules/Gadgets/mch_cap.lua (MCH-003 v3 as cited) and mch_score.lua (SCO-001 v1). Both keep their hooks
//             at their layers (-30, 0) and call this rule from them: no engine-owned hook
// Switch:     kt1_unitcap = "" (family kt1_fam_match) / 0 / 1 / check
// Config:     none. Setup: Start(cap or nil, commonMode, strict) from mch_cap's Initialize (it reads the options)
// State:      counted units, counts, caps, waiting producers: fed by the gadget's unit call-ins; not saved (Unknown)
// Writes:     none to the engine: the gadget publishes the params, gives the restore orders and writes the score params
// Check:      the gadget's Lua decides; each answer is given to Check::Native by the bridge under the same keys the Lua
//             answers ("create" def builder, "transfer" def team, "capture" team def, "spawn" def team, "restore" p,
//             "count" team, "cap" team)
// Lua (synced handles only), Spring.KT1.UnitCap:
//   Start(cap|nil, common, strict, gaia)      Exempt(defID)          Created(u, def, team)  Destroyed(u)  Given(u, def, team)
//   Count(team) CapOf(team) AtCap(team[, extra]) SetCap(team, n) Bypass(bool) Enforced()
//   AllowCreation(def, builder|nil, team, x|nil, y, z, facing, frame) -> allow, flag (1 set, 0 cleared, nil none)
//   AllowTransfer(def, team) AllowCapture(team, targetDef|nil) AllowSpawn(def|nil, team)
//   NextRestore(after) -> p, def, x|nil, y, z, facing, or nothing (in unit id order; drops invalid producers)
//   Restored(p, frame)   CapShare(mode, defeatedCap, {{id, allied}, ...}) -> { [id] = n }
//   Tally(defID, team, attackerTeam|nil, progress) -> { {team, key, value}, ... }

#include "Game/KT1/Core/UnitCap/UnitCapCore.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"

#include <string>
#include <vector>

namespace KT1 {
namespace {

namespace UC = Core::UnitCap;
using N = Core::DetMath::LuaNumber;

constexpr const char* NAME = "UnitCap";

class UnitCap : public Rule {
public:
	UnitCap() : Rule({NAME, 1, true, "LuaRules/Gadgets/mch_cap.lua; mch_score.lua", false, true, false, Core::Registry::Persist::Unknown}) {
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
		for (const UnitDef& ud : unitDefHandler->GetUnitDefsVec()) {
			if (ud.id <= 0) continue;
			const auto it = ud.customParams.find("cap_exempt");
			if (it != ud.customParams.end() && it->second == "1") cap.exempt.insert(ud.id);
		}
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "Start", LStart);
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
		LuaPushRawNamedCFunc(L, "AllowSpawn", LAllowSpawn);
		LuaPushRawNamedCFunc(L, "NextRestore", LNextRestore);
		LuaPushRawNamedCFunc(L, "Restored", LRestored);
		LuaPushRawNamedCFunc(L, "CapShare", LCapShare);
		LuaPushRawNamedCFunc(L, "Tally", LTally);
	}

private:
	static UnitCap* Self(lua_State* L) {
		UnitCap* r = static_cast<UnitCap*>(Registry::Get().Find(NAME));
		return (r != nullptr && r->Enabled() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
	}
	void Native(const char* what, int a, int b, float v) const {
		if (SwitchMode() == Mode::Check) Check::Native(NAME, what, a, b, 0, v);
	}
	static int OptInt(lua_State* L, int i, int none) { return lua_isnumber(L, i) ? lua_toint(L, i) : none; }
	static void PushN(lua_State* L, N v) { lua_pushnumber(L, v); }   // +inf is math.huge

	static int LStart(lua_State* L) {
		UnitCap* r = Self(L);
		if (r == nullptr) return 0;
		const bool hasCap = lua_isnumber(L, 1);
		r->cap.commonMode = lua_toboolean(L, 2) != 0;
		r->cap.strict = lua_toboolean(L, 3) != 0;
		r->cap.gaia = luaL_checkint(L, 4);
		std::vector<int32_t> teams;
		for (int t = 0; t < teamHandler.ActiveTeams(); ++t) teams.push_back(t);
		r->cap.Start(teams, hasCap, hasCap ? N(lua_tonumber(L, 1)) : N(0));
		return 0;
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
		r->Native("count", t, 0, float(n));
		lua_pushnumber(L, n);
		return 1;
	}
	static int LCapOf(lua_State* L) {
		UnitCap* r = Self(L);
		if (r == nullptr) return 0;
		const int t = luaL_checkint(L, 1);
		const N c = r->cap.CapOf(r->world, t);
		r->Native("cap", t, 0, c);
		PushN(L, c);
		return 1;
	}
	static int LAtCap(lua_State* L) {
		UnitCap* r = Self(L);
		if (r == nullptr) return 0;
		lua_pushboolean(L, r->cap.AtCap(r->world, luaL_checkint(L, 1), OptInt(L, 2, 0)));
		return 1;
	}
	static int LSetCap(lua_State* L) { UnitCap* r = Self(L); if (r != nullptr) r->cap.SetCap(r->world, luaL_checkint(L, 1), N(luaL_checknumber(L, 2))); return 0; }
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
		r->Native("create", def, builder, a.allow ? 1.0f : 0.0f);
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
		if (r == nullptr) return 0;
		const int after = OptInt(L, 1, -1);
		auto it = r->cap.waiting.upper_bound(after);
		while (it != r->cap.waiting.end()) {
			const int32_t p = it->first;
			const CUnit* u = unitHandler.GetUnit(p);
			if (u == nullptr) { it = r->cap.waiting.erase(it); continue; }
			if (!it->second.restored && !r->cap.AtCap(r->world, u->team)) {
				const UC::Wait& w = it->second;
				r->Native("restore", p, 0, 1.0f);
				lua_pushnumber(L, p);
				lua_pushnumber(L, w.def);
				if (!w.hasPos) return 2;
				lua_pushnumber(L, w.x);
				lua_pushnumber(L, w.y);
				lua_pushnumber(L, w.z);
				lua_pushnumber(L, w.facing);
				return 6;
			}
			++it;
		}
		return 0;
	}
	static int LRestored(lua_State* L) {
		UnitCap* r = Self(L);
		if (r == nullptr) return 0;
		auto it = r->cap.waiting.find(luaL_checkint(L, 1));
		if (it != r->cap.waiting.end()) { it->second.restored = true; it->second.restoredAt = luaL_checkint(L, 2); }
		return 0;
	}

	static int LCapShare(lua_State* L) {
		if (Self(L) == nullptr) return 0;
		const std::string mode = luaL_checkstring(L, 1);
		const N defeated = N(luaL_checknumber(L, 2));
		luaL_checktype(L, 3, LUA_TTABLE);
		std::vector<UC::Remaining> rem;
		for (int i = 1;; ++i) {
			lua_rawgeti(L, 3, i);
			if (!lua_istable(L, -1)) { lua_pop(L, 1); break; }
			lua_getfield(L, -1, "id");
			lua_getfield(L, -2, "allied");
			rem.push_back({lua_toint(L, -2), lua_toboolean(L, -1) != 0});
			lua_pop(L, 3);
		}
		const auto out = UC::CapShare(mode, defeated, rem);
		lua_createtable(L, 0, static_cast<int>(out.size()));
		for (const auto& [id, n] : out) { lua_pushnumber(L, id); lua_pushnumber(L, n); lua_rawset(L, -3); }
		return 1;
	}

	static int LTally(lua_State* L) {
		if (Self(L) == nullptr) return 0;
		const UnitDef* ud = unitDefHandler->GetUnitDefByID(luaL_checkint(L, 1));
		if (ud == nullptr) return 0;
		const int team = luaL_checkint(L, 2);
		const bool hasAttacker = lua_isnumber(L, 3);
		const int at = hasAttacker ? lua_toint(L, 3) : -1;
		const N progress = lua_isnumber(L, 4) ? N(lua_tonumber(L, 4)) : N(1);
		const bool enemy = hasAttacker && teamHandler.IsValidTeam(at) && teamHandler.IsValidTeam(team) && !teamHandler.AlliedTeams(at, team);
		const auto cp = ud->customParams.find("command_unit");
		const bool cmd = cp != ud->customParams.end() && cp->second == "1";
		const auto adds = UC::Tally(N(ud->cost.metal), N(ud->cost.energy), cmd, team, hasAttacker, at, enemy, progress);
		lua_createtable(L, static_cast<int>(adds.size()), 0);
		for (size_t i = 0; i < adds.size(); ++i) {
			lua_createtable(L, 3, 0);
			lua_pushnumber(L, adds[i].team); lua_rawseti(L, -2, 1);
			lua_pushstring(L, adds[i].key); lua_rawseti(L, -2, 2);
			lua_pushnumber(L, adds[i].value); lua_rawseti(L, -2, 3);
			lua_rawseti(L, -2, static_cast<int>(i + 1));
		}
		return 1;
	}

	UC::Cap cap;
	UC::World world;
};

} // namespace

KT1_REGISTER_SYSTEM(UnitCap, 3300, UnitCap)

} // namespace KT1
