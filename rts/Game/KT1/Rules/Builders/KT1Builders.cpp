/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Builders (version 1). The construction economy's builder walk (ECO-004, ECO-006, ECO-007, ECO-012): which builders have
// work this frame, read in the engine in one call instead of two engine reads per builder (about 370 builders, most of them idle).
//
// Replaces:   the idle-builder test of LuaRules/Gadgets/game_eco.lua's GameFrame (Spring.GetUnitIsBuilding and
//             Spring.GetUnitCommands(b, 0) for every builder, in SortedPairs order); the gadget stays and walks Busy()'s list
//             instead; everything it does with a busy builder (targets, set-up, holds, requests, settlement) is unchanged
// Switch:     mod option kt1_builders (default off)
// Config:     gamedata/kt1/builders.lua or, with kt1_jsonconfig, data/kt1/builders.json (no tuning values; the file says so)
// Unit data:  which unit defs count as factories: pushed once by the gadget (SetFactoryDefs), from its own isFactoryDef
// Timer:      KT1::Builders (each Busy() call)
// Lua:        Spring.KT1.Builders.Busy() -> { unitID, ... } ascending: every builder or factory unit (a CBuilder or CFactory) that is
//               building something, is a factory def, or has a command in its queue; read at the call (synced only)
//             Spring.KT1.Builders.SetFactoryDefs({ defID, ... })   synced only
// Same as the Lua: the gadget visited every builder in ascending id (SortedPairs) and skipped one with no target, not a factory and an
// empty queue; Busy() is that test, made at the same moment (the gadget calls it where its loop starts), in the same order. A
// builder that only becomes busy during the gadget's own loop (an order given by a callback inside it) is seen next frame.
// Determinism: ids ascending; reads synced state only; no thread, clock or hash order.
// Saved game: Persist::Saved (LUA-FREE H06 part 2), Core/Builders/BuildersState.h: the factory defs the gadget pushed once (its
//             Initialize; its saved Lua does not push them again). Busy() reads everything else at the call; its id list is scratch.
// Doc:        game-build docs/engine/rules/builders.md

#include <algorithm>
#include <memory>
#include <vector>

#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Core/Builders/BuildersState.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Units/UnitTypes/Factory.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {
namespace {

class Builders : public Rule {
public:
	// saves its state in a saved game (LUA-FREE H06)
	Builders() : Rule({"Builders", 1, true, "LuaRules/Gadgets/game_eco.lua (idle-builder test of the builder walk)", false, false, false,
		Core::Registry::Persist::Saved}) {}

	void Start() override { state.Reset(unitDefHandler->NumUnitDefs()); }

	uint32_t SaveVersion() const override { return Core::Builders::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { state.Save(out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		return version == Core::Builders::SAVE_VERSION && state.Load(in);
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "Busy", LBusy);
		LuaPushRawNamedCFunc(L, "SetFactoryDefs", LSetFactoryDefs);
	}

private:
	static Builders* SyncedSelf(lua_State* L) {
		Builders* r = static_cast<Builders*>(Registry::Get().Find("Builders"));
		return (r != nullptr && r->Enabled() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
	}

	static int LBusy(lua_State* L) {
		Builders* r = SyncedSelf(L);
		if (r == nullptr) return 0;
		ScopedTimer t(hashString("KT1::Builders"));
		std::vector<int>& ids = r->ids;
		ids.clear();
		for (const CUnit* u : unitHandler.GetActiveUnits()) {
			const CBuilder* b = dynamic_cast<const CBuilder*>(u);
			const CFactory* f = (b == nullptr) ? dynamic_cast<const CFactory*>(u) : nullptr;
			if (b == nullptr && f == nullptr) continue;
			const int d = u->unitDef->id;
			bool busy = (b != nullptr && b->curBuild != nullptr) || (f != nullptr && f->curBuild != nullptr);
			if (!busy && r->state.IsFactory(d)) busy = true;
			if (!busy && u->commandAI != nullptr && !u->commandAI->commandQue.empty()) busy = true;
			if (busy) ids.push_back(u->id);
		}
		std::sort(ids.begin(), ids.end());   // the active list is in synced order, not id order
		lua_createtable(L, (int)ids.size(), 0);
		for (size_t i = 0; i < ids.size(); ++i) { lua_pushnumber(L, ids[i]); lua_rawseti(L, -2, (int)i + 1); }
		return 1;
	}

	static int LSetFactoryDefs(lua_State* L) {
		Builders* r = SyncedSelf(L);
		if (r == nullptr) return 0;
		luaL_checktype(L, 1, LUA_TTABLE);
		std::vector<int> defs;
		for (int i = 1; ; ++i) {
			lua_rawgeti(L, 1, i);
			if (lua_isnil(L, -1)) { lua_pop(L, 1); break; }
			defs.push_back(lua_toint(L, -1));
			lua_pop(L, 1);
		}
		r->state.SetFactories(defs);
		return 0;
	}

	Core::Builders::State state;    // per def id: the gadget's isFactoryDef (saved)
	std::vector<int> ids;           // scratch (not state: cleared before each use)
};

} // namespace

KT1_REGISTER_SYSTEM(Builders, 700, Builders)

} // namespace KT1
