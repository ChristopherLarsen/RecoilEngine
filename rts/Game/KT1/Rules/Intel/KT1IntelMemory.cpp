/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: IntelMemory (version 1). What each army remembers: structures seen, and last-known markers (REQ INT-006).
//
// Replaces:   the memory and last-known state of LuaRules/Gadgets/int_coverage.lua (F.Structs, LastKnown, ExpireLastKnown,
//             the record parts of F.OnState, UnitDestroyed, Groups and the army loop)
// Switch:     mod option kt1_intelmemory = 0 / 1 / check
// Phase:      none of its own: int_coverage calls it at its own places in its frame, so the order of changes is the Lua's.
//             What an army sees (a swept record's place) and the ghost and LOS calls stay in int_coverage
// State:      per army its records, markers and watched structures (Core/Intel/IntelMemoryCore.h); saved with the game,
//             versions included (LUA-FREE H06 part 2: int_coverage's saved readers hold tables made at a version)
// Check:      the same calls beside the Lua's; once a second int_coverage has Report give the army's state to Host/Check and
//             answers it from its own tables. It writes only its own state in every mode: no engine write, no order, no event
// Lua:        Spring.KT1.IntelMemory, synced callers only (below). The engine never calls Lua
// Doc:        game-build docs/engine/rules/intel-memory.md

#include <algorithm>
#include <vector>

#include "IntelMemoryApi.h"

#include "Game/KT1/Core/Intel/IntelMemoryCore.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/SyncState.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"

#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1 {
namespace {

namespace Mem = Core::IntelMemory;

class SimUnits : public Mem::Units {
public:
	Mem::UnitNow Unit(int id) const override {
		Mem::UnitNow now;
		if (id < 0 || id >= static_cast<int>(unitHandler.MaxUnits())) return now;
		const CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr) return now;
		now.exists = true;
		now.dead = u->isDead;
		now.allyTeam = u->allyteam;
		now.team = u->team;
		now.def = u->unitDef->id;
		now.x = u->pos.x;
		now.z = u->pos.z;
		now.health = u->health;
		now.maxHealth = u->maxHealth;
		now.build = u->buildProgress;
		return now;
	}
};

class IntelMemory : public Rule {
public:
	// synced, default on (proof complete 2026-11-29), check-safe, no fakes; saves its state (LUA-FREE H06)
	IntelMemory() : Rule({"IntelMemory", 1, true, "LuaRules/Gadgets/int_coverage.lua (structure memory, last-known markers)",
	                      true, true, false, Core::Registry::Persist::Saved}) {}

	void Start() override {
		memory.Clear();
		// in check the state is a shadow and stays out of the checksum (KT1Register.h)
		if (SwitchMode() == Mode::On)
			SyncState::Add("IntelMemory", "armies", [this](Core::SimHost::StateHash& h) { memory.Hash(h); });
	}

	uint32_t SaveVersion() const override { return Mem::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { memory.Save(out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override { return version == Mem::SAVE_VERSION && memory.Load(in); }

	// OnChange(a, u, before, now, track, markers, x, z, frame) -> 0, 1 (marker set), 2 (marker dropped); before: nil or a code
	// Watch(a, u, on)            See(a, u, x, z, defID)        Structures(a, group)
	// Sweep(a, group, mod, rem, dropDead) -> { u, sure, x, z, ... }
	// Drop(a, u)                 Died(a, u, sees)              Unwatch(u)
	// Union(a, b) -> { u, dead, ... }                          Expire(frame, fade) -> { a, u, ... }
	// Version(a) -> records, markers
	// List(a) -> { [u] = { x, z, defID, dead, team, health, maxHealth } } or nil     Marks(a) -> { [u] = { x, z, f } } or nil
	// Report(a)                  check mode: army a's records and markers to Host/Check ("IntelMemory", <what>, a, u)
	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "OnChange", LOnChange);
		LuaPushRawNamedCFunc(L, "Watch", LWatch);
		LuaPushRawNamedCFunc(L, "See", LSee);
		LuaPushRawNamedCFunc(L, "Structures", LStructures);
		LuaPushRawNamedCFunc(L, "Sweep", LSweep);
		LuaPushRawNamedCFunc(L, "Drop", LDrop);
		LuaPushRawNamedCFunc(L, "Died", LDied);
		LuaPushRawNamedCFunc(L, "Unwatch", LUnwatch);
		LuaPushRawNamedCFunc(L, "Union", LUnion);
		LuaPushRawNamedCFunc(L, "Expire", LExpire);
		LuaPushRawNamedCFunc(L, "Version", LVersion);
		LuaPushRawNamedCFunc(L, "List", LList);
		LuaPushRawNamedCFunc(L, "Marks", LMarks);
		LuaPushRawNamedCFunc(L, "Report", LReport);
	}

	const std::map<int, Mem::Record>* Records(int a) const { return memory.Records(a); }   // IntelMemoryApi.h
	Mem::Memory& NativeMemory() { return memory; }
	const Mem::Units& NativeUnits() const { return units; }

private:
	static IntelMemory* Self(lua_State* L) {
		if (!CLuaHandle::GetHandleSynced(L)) return nullptr;
		Rule* r = Registry::Get().Find("IntelMemory");
		return (r != nullptr && r->Enabled()) ? static_cast<IntelMemory*>(r) : nullptr;
	}

	static Mem::Seen State(lua_State* L, int i) {
		if (lua_isnoneornil(L, i)) return Mem::Seen::Nothing;
		return static_cast<Mem::Seen>(std::clamp(luaL_checkint(L, i), 0, 2));   // DESIGN: none, contact, seen
	}

	// the group's ally teams: a Lua array
	const std::vector<int>& Group(lua_State* L, int i) {
		luaL_checktype(L, i, LUA_TTABLE);
		group.clear();
		const int n = static_cast<int>(lua_objlen(L, i));
		for (int k = 1; k <= n; ++k) {
			lua_rawgeti(L, i, k);
			group.push_back(lua_toint(L, -1));
			lua_pop(L, 1);
		}
		return group;
	}

	static void Item(lua_State* L, int& n, float v) { lua_pushnumber(L, v); lua_rawseti(L, -2, ++n); }
	static void Item(lua_State* L, int& n, bool v) { lua_pushboolean(L, v); lua_rawseti(L, -2, ++n); }
	static void Field(lua_State* L, const char* key, float v) { lua_pushnumber(L, v); lua_setfield(L, -2, key); }

	static int LOnChange(lua_State* L) {
		IntelMemory* r = Self(L);
		if (r == nullptr) return 0;
		const int a = luaL_checkint(L, 1), u = luaL_checkint(L, 2);
		Mem::Change c;
		c.before = State(L, 3);   // DESIGN: Lua argument places and values per entry
		c.now = State(L, 4);   // DESIGN: Lua argument places and values per entry
		c.track = lua_toboolean(L, 5);
		c.markers = lua_toboolean(L, 6);
		c.x = luaL_checkfloat(L, 7);
		c.z = luaL_checkfloat(L, 8);
		c.frame = luaL_checkint(L, 9);
		const int code = static_cast<int>(r->memory.OnChange(a, u, c, r->units));
		r->Compare("change", a, u, 0, static_cast<float>(code));
		lua_pushnumber(L, code);
		return 1;
	}

	static int LWatch(lua_State* L) {
		if (IntelMemory* r = Self(L)) r->memory.Watch(luaL_checkint(L, 1), luaL_checkint(L, 2), lua_toboolean(L, 3));
		return 0;
	}

	static int LSee(lua_State* L) {
		if (IntelMemory* r = Self(L))
			r->memory.See(luaL_checkint(L, 1), luaL_checkint(L, 2), luaL_checkfloat(L, 3), luaL_checkfloat(L, 4), luaL_checkint(L, 5));
		return 0;
	}

	static int LStructures(lua_State* L) {
		if (IntelMemory* r = Self(L)) r->memory.Structures(luaL_checkint(L, 1), r->Group(L, 2), r->units);   // DESIGN: Lua argument places and values per entry
		return 0;
	}

	static int LSweep(lua_State* L) {
		IntelMemory* r = Self(L);
		if (r == nullptr) return 0;
		const int a = luaL_checkint(L, 1);
		const std::vector<int>& g = r->Group(L, 2);   // DESIGN: Lua argument places and values per entry
		r->swept.clear();
		r->memory.Sweep(a, g, luaL_checkint(L, 3), luaL_checkint(L, 4), lua_toboolean(L, 5), r->units, r->swept);
		if (r->swept.empty()) return 0;         // most calls: no table made
		lua_createtable(L, static_cast<int>(r->swept.size()) * 4, 0);   // DESIGN: four values a candidate
		int n = 0;
		for (const Mem::Candidate& c : r->swept) {
			Item(L, n, static_cast<float>(c.unit));
			Item(L, n, c.sure);
			Item(L, n, c.x);
			Item(L, n, c.z);
		}
		return 1;
	}

	static int LDrop(lua_State* L) {
		if (IntelMemory* r = Self(L)) r->memory.Drop(luaL_checkint(L, 1), luaL_checkint(L, 2));
		return 0;
	}

	static int LDied(lua_State* L) {
		if (IntelMemory* r = Self(L)) r->memory.Died(luaL_checkint(L, 1), luaL_checkint(L, 2), lua_toboolean(L, 3));
		return 0;
	}

	static int LUnwatch(lua_State* L) {
		if (IntelMemory* r = Self(L)) r->memory.Unwatch(luaL_checkint(L, 1));
		return 0;
	}

	static int LUnion(lua_State* L) {
		IntelMemory* r = Self(L);
		if (r == nullptr) return 0;
		r->copied.clear();
		const int a = luaL_checkint(L, 1), b = luaL_checkint(L, 2);
		r->memory.Union(a, b, r->copied);
		for (const Mem::Copied& c : r->copied) r->Compare("union", a, c.unit, b, c.dead ? 1.0f : 0.0f);
		if (r->copied.empty()) return 0;
		lua_createtable(L, static_cast<int>(r->copied.size()) * 2, 0);
		int n = 0;
		for (const Mem::Copied& c : r->copied) {
			Item(L, n, static_cast<float>(c.unit));
			Item(L, n, c.dead);
		}
		return 1;
	}

	static int LExpire(lua_State* L) {
		IntelMemory* r = Self(L);
		if (r == nullptr) return 0;
		r->expired.clear();
		r->memory.Expire(luaL_checkint(L, 1), luaL_checkfloat(L, 2), r->expired);
		for (const Mem::Expired& e : r->expired) r->Compare("expire", e.army, e.unit, 0, 1.0f);
		if (r->expired.empty()) return 0;
		lua_createtable(L, static_cast<int>(r->expired.size()) * 2, 0);
		int n = 0;
		for (const Mem::Expired& e : r->expired) {
			Item(L, n, static_cast<float>(e.army));
			Item(L, n, static_cast<float>(e.unit));
		}
		return 1;
	}

	static int LVersion(lua_State* L) {
		IntelMemory* r = Self(L);
		if (r == nullptr) return 0;
		const int a = luaL_checkint(L, 1);
		lua_pushnumber(L, r->memory.RecordVersion(a));
		lua_pushnumber(L, r->memory.MarkVersion(a));
		return 2;
	}

	static int LList(lua_State* L) {
		IntelMemory* r = Self(L);
		if (r == nullptr) return 0;
		const auto* records = r->memory.Records(luaL_checkint(L, 1));
		if (records == nullptr) return 0;
		lua_createtable(L, 0, static_cast<int>(records->size()));
		for (const auto& [u, m] : *records) {
			lua_createtable(L, 0, 7);                               // DESIGN: the record's fields
			Field(L, "x", m.x);
			Field(L, "z", m.z);
			Field(L, "defID", static_cast<float>(m.def));
			if (m.dead) { lua_pushboolean(L, true); lua_setfield(L, -2, "dead"); }
			if (m.snapshot) {
				Field(L, "team", static_cast<float>(m.team));
				Field(L, "health", m.health);
				Field(L, "maxHealth", m.maxHealth);
			}
			lua_rawseti(L, -2, u);
		}
		return 1;
	}

	static int LMarks(lua_State* L) {
		IntelMemory* r = Self(L);
		if (r == nullptr) return 0;
		const auto* marks = r->memory.Marks(luaL_checkint(L, 1));
		if (marks == nullptr) return 0;
		lua_createtable(L, 0, static_cast<int>(marks->size()));
		for (const auto& [u, m] : *marks) {
			lua_createtable(L, 0, 3);                               // DESIGN: x, z, f
			Field(L, "x", m.x);
			Field(L, "z", m.z);
			Field(L, "f", static_cast<float>(m.frame));
			lua_rawseti(L, -2, u);
		}
		return 1;
	}

	// check mode: what a call answered, beside int_coverage's own answer
	void Compare(const char* what, int a, int u, int b, float v) const {
		if (SwitchMode() == Mode::Check) Check::Native("IntelMemory", what, a, u, b, v);
	}

	static void Answer(const char* what, int a, int u, float v) { Check::Native("IntelMemory", what, a, u, 0, v); }

	// absent values (no snapshot) answer -1, as int_coverage does
	static int LReport(lua_State* L) {
		IntelMemory* r = Self(L);
		if (r == nullptr || r->SwitchMode() != Mode::Check) return 0;
		const int a = luaL_checkint(L, 1);
		const auto* records = r->memory.Records(a);
		const auto* marks = r->memory.Marks(a);
		Answer("records", a, 0, records == nullptr ? 0.0f : static_cast<float>(records->size()));
		Answer("marks", a, 0, marks == nullptr ? 0.0f : static_cast<float>(marks->size()));
		if (records != nullptr)
			for (const auto& [u, m] : *records) {
				Answer("x", a, u, m.x);
				Answer("z", a, u, m.z);
				Answer("def", a, u, static_cast<float>(m.def));
				Answer("dead", a, u, m.dead ? 1.0f : 0.0f);
				Answer("team", a, u, m.snapshot ? static_cast<float>(m.team) : -1.0f);
				Answer("health", a, u, m.snapshot ? m.health : -1.0f);
				Answer("maxhealth", a, u, m.snapshot ? m.maxHealth : -1.0f);
			}
		if (marks != nullptr)
			for (const auto& [u, m] : *marks) {
				Answer("mark_x", a, u, m.x);
				Answer("mark_z", a, u, m.z);
				Answer("mark_f", a, u, static_cast<float>(m.frame));
			}
		return 0;
	}

	Mem::Memory memory;
	SimUnits units;
	std::vector<int> group;                 // scratch
	std::vector<Mem::Candidate> swept;
	std::vector<Mem::Copied> copied;
	std::vector<Mem::Expired> expired;
};

} // namespace

const std::map<int, Core::IntelMemory::Record>* IntelMemoryApi::Records(int allyTeam) {
	const Rule* r = Registry::Get().Find("IntelMemory");
	return r != nullptr && r->Enabled() ? static_cast<const IntelMemory*>(r)->Records(allyTeam) : nullptr;
}

Core::IntelMemory::Memory* IntelMemoryApi::Get() {
	Rule* r = Registry::Get().Find("IntelMemory");
	return r != nullptr && r->SwitchMode() == Rule::Mode::On ? &static_cast<IntelMemory*>(r)->NativeMemory() : nullptr;
}

const Core::IntelMemory::Units* IntelMemoryApi::UnitReads() {
	const Rule* r = Registry::Get().Find("IntelMemory");
	return r != nullptr && r->SwitchMode() == Rule::Mode::On ? &static_cast<const IntelMemory*>(r)->NativeUnits() : nullptr;
}

KT1_REGISTER_SYSTEM(IntelMemory, 4010, IntelMemory)   // the after-move range (KT1Register.h); no GameFrame

} // namespace KT1
