/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: PassHold (version 1; LUA-FREE S23). A light own unit is held still, and does not block, while a heavy own unit passes it.
//
// Replaces:   the hold and release of LuaRules/Gadgets/mov_own_pass.lua (the rule OwnPass finds the pairs). While it is on that gadget hands over.
// Switch:     mod option kt1_passhold (default off)
// Config:     none: values and sizes come from the gadget, and are saved
// Timer:      KT1::PassHold
// Lua:        Spring.KT1.PassHold, synced callers only: Values(apart, check steps)  Size(def, elmos)  Destroyed(u)
//             Frame(f, { light, heavy, ... } | nil) -> { lights released, ... } | nil
// Synced:     yes; saved (Persist::Saved)
//
// Differences from the Lua: held units are looked at in ascending id (the Lua: its table's order); the result of one does not read another's.
// KT1 lint: allow direct-write the gadget's writes; the rule has no check mode
#pragma GCC optimize("fp-contract=off")

#include <vector>

#include "Game/KT1/Core/PassHold/PassHoldState.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandQueue.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "System/SpringMath.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace PH = Core::PassHold;

namespace {

constexpr const char* NAME = "PassHold";

float Sq(float v) { return math::pow(v, 2.0f); }   // DESIGN: Lua's ^ 2
void SetBlocking(CUnit& u, bool blocking, bool solid) {   // SetUnitBlocking(u, blocking, solid)
	if (solid) u.SetCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);
	else u.ClearCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);
	if (blocking) u.Block();
	else u.UnBlock();
}

class PassHold : public Rule {
public:
	PassHold() : Rule({NAME, 1, true, "LuaRules/Gadgets/mov_own_pass.lua (hold and release)", false, false, true, Core::Registry::Persist::Saved}) {}
	void Start() override { CTimeProfiler::RegisterTimer("KT1::PassHold"); }
	uint32_t SaveVersion() const override { return PH::SAVE_VERSION; }
	void Save(Core::Registry::Writer& w) const override {
		PH::State copy = state;
		Core::Registry::WalkOut a(w);
		a(copy);
	}
	bool Load(Core::Registry::Reader& r, uint32_t version) override {
		if (version != PH::SAVE_VERSION) return false;
		Core::Registry::WalkIn a(r);
		a(state);
		return a.Ok();
	}
	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "Values", LValues);
		LuaPushRawNamedCFunc(L, "Size", LSize);
		LuaPushRawNamedCFunc(L, "Destroyed", LDestroyed);
		LuaPushRawNamedCFunc(L, "Frame", LFrame);
	}

private:
	static PassHold* Self(lua_State* L) {
		Rule* r = CLuaHandle::GetHandleSynced(L) ? Registry::Get().Find(NAME) : nullptr;
		if (r == nullptr || r->SwitchMode() != Mode::On) luaL_error(L, "KT1.PassHold is off or not asked by synced code");
		return static_cast<PassHold*>(r);
	}
	float SizeOf(const CUnit& u) const {
		const auto it = state.sizes.find(u.unitDef->id);
		return it != state.sizes.end() ? it->second : u.radius;
	}
	bool Apart(const CUnit* a, const CUnit* b) const {
		if (a == nullptr || b == nullptr) return true;
		const float r = SizeOf(*a) + SizeOf(*b) + state.apart;
		return Sq(a->pos.x - b->pos.x) + Sq(a->pos.z - b->pos.z) > r * r;
	}
	bool Open(int32_t light, int32_t heavy) {
		CUnit* u = Doors::Unit(light);
		if (u == nullptr || Doors::Unit(heavy) == nullptr) return false;
		u->EnableScriptMoveType();     // held still, the engine's push does not move it
		state.open[light] = {heavy, u->HasPhysicalStateBit(CSolidObject::PSTATE_BIT_BLOCKING), u->HasCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS)};
		SetBlocking(*u, false, false); // both: the engine pushes any blocking unit
		return true;
	}
	void Free(CUnit& u, const PH::Hold& h) {
		// an order given while it was held could not start its move type: the queue is given again once it is free
		const CCommandQueue& q = Doors::Queue(u);
		const std::vector<Command> queue(q.begin(), q.end());
		u.DisableScriptMoveType();
		SetBlocking(u, h.blocking, h.solid);
		if (queue.empty()) return;
		Doors::Order(u, CMD_STOP, {});
		for (size_t i = 0; i < queue.size(); ++i) {
			std::vector<float> params;
			for (unsigned k = 0; k < queue[i].GetNumParams(); ++k) params.push_back(queue[i].GetParam(k));
			Doors::Order(u, queue[i].GetID(), params, i == 0 ? 0 : SHIFT_KEY);
		}
	}
	void Release(std::vector<int32_t>& closed) {
		const std::map<int32_t, PH::Hold> list = state.open;
		for (const auto& [light, h] : list) {
			CUnit* u = Doors::Unit(light);
			// one that is given an order is released at once
			if (!Apart(u, Doors::Unit(h.heavy)) && Doors::Queue(*u).empty()) continue;
			if (u != nullptr) Free(*u, h);
			state.open.erase(light);
			closed.push_back(light);
		}
	}

	static int LValues(lua_State* L) {
		PassHold* r = Self(L);
		r->state.apart = luaL_checkfloat(L, 1);
		r->state.check = luaL_checkint(L, 2);
		return 0;
	}
	static int LSize(lua_State* L) {
		Self(L)->state.sizes[luaL_checkint(L, 1)] = luaL_checkfloat(L, 2);
		return 0;
	}
	static int LDestroyed(lua_State* L) {
		Self(L)->state.open.erase(luaL_checkint(L, 1));
		return 0;
	}
	static int LFrame(lua_State* L) {
		PassHold* r = Self(L);
		ScopedTimer t(hashString("KT1::PassHold"));
		std::vector<int32_t> closed;
		const int n = lua_istable(L, 2) ? static_cast<int>(lua_objlen(L, 2)) : 0;
		for (int i = 1; i + 1 <= n; i += 2) {   // DESIGN: pairs
			lua_rawgeti(L, 2, i);
			lua_rawgeti(L, 2, i + 1);
			const int32_t light = lua_toint(L, -2), heavy = lua_toint(L, -1);
			lua_pop(L, 2);
			if (!r->Open(light, heavy)) closed.push_back(light);
		}
		if (luaL_checkint(L, 1) % r->state.check == 0) r->Release(closed);
		if (closed.empty()) return 0;
		lua_createtable(L, static_cast<int>(closed.size()), 0);
		for (size_t i = 0; i < closed.size(); ++i) {
			lua_pushnumber(L, closed[i]);
			lua_rawseti(L, -2, static_cast<int>(i) + 1);
		}
		return 1;
	}

	PH::State state;
};

} // namespace

// ORDER: 4820, no phase: the gadget calls it
KT1_REGISTER_SYSTEM(PassHold, 4820, PassHold)

} // namespace KT1
