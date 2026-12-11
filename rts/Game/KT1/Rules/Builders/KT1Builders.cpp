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
//             customParams kt1_builders_underwater_build_lock = "1" (KT1UnitData.h, read once in Start): a mobile factory
//               that may not build while submerged (10-095; the game sets it on its Tempest/Fatboy analogs only)
// Timer:      KT1::Builders (each Busy() call)
// Lua:        Spring.KT1.Builders.Busy() -> { unitID, ... } ascending: every builder or factory unit (a CBuilder or CFactory) that is
//               building something, is a factory def, or has a command in its queue; read at the call (synced only)
//             Spring.KT1.Builders.SetFactoryDefs({ defID, ... })   synced only
//             Spring.KT1.Builders.UnderwaterLocked(unitID) -> bool: a flagged unit on Seabed/Sub; read at the call (synced only)
//               Recoil has no per-unit build restriction, so this read hides the build list and refuses new build orders while locked
// Same as the Lua: the gadget visited every builder in ascending id (SortedPairs) and skipped one with no target, not a factory and an
// empty queue; Busy() is that test, made at the same moment (the gadget calls it where its loop starts), in the same order. A
// builder that only becomes busy during the gadget's own loop (an order given by a callback inside it) is seen next frame.
// Underwater (10-095): GameFrame stops a flagged CBuilder/CFactory that is locked on Seabed/Sub and has work queued
// (curBuild or a non-empty queue): CMD_STOP clears the whole queue and the engine's StopBuild destroys the unfinished
// unit being built. Stateless per frame (the layer is read at the call), so a factory completed already submerged starts
// blocked; leaving to Land/Water needs no restore here, the Lua read above simply goes false and the player re-queues.
// Determinism: ids ascending; reads synced state only; no thread, clock or hash order.
// Saved game: Persist::Saved (LUA-FREE H06 part 2), Core/Builders/BuildersState.h: the factory defs the gadget pushed once (its
//             Initialize; its saved Lua does not push them again). Busy() reads everything else at the call; its id list is scratch.
//             The underwater flag is per-def data read in Start; it is not saved and no Persist version changes.
// Doc:        game-build docs/engine/rules/builders.md

#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>

#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Core/Builders/BuildersState.h"
#include "Game/KT1/Core/Builders/UnderwaterLock.h"
#include "Game/KT1/KT1UnitData.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/Units/CommandAI/Command.h"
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

namespace CB = Core::Builders;

class Builders : public Rule {
public:
	// saves its state in a saved game (LUA-FREE H06)
	Builders() : Rule({"Builders", 1, true, "LuaRules/Gadgets/game_eco.lua (idle-builder test of the builder walk)", false, false, false,
		Core::Registry::Persist::Saved}) {}

	void Start() override {
		state.Reset(unitDefHandler->NumUnitDefs());
		const int n = unitDefHandler->NumUnitDefs();
		underwaterDef.assign(n + 1, 0);
		for (int d = 1; d <= n; ++d)
			underwaterDef[d] = DefBool(unitDefHandler->GetUnitDefByID(d), "builders", "underwater_build_lock", false) ? 1 : 0;
		anyUnderwater = std::find(underwaterDef.begin(), underwaterDef.end(), 1) != underwaterDef.end();
	}

	void GameFrame(int) override {
		if (!anyUnderwater) return;
		ids.clear();
		for (const CUnit* u : unitHandler.GetActiveUnits()) {
			const int d = u->unitDef->id;
			if (!Flagged(d)) continue;
			const CBuilder* b = dynamic_cast<const CBuilder*>(u);
			const CFactory* f = (b == nullptr) ? dynamic_cast<const CFactory*>(u) : nullptr;
			if (b == nullptr && f == nullptr) continue;
			if (!LockedNow(Flagged(d), *u)) continue;
			const bool busy = (b != nullptr && b->curBuild != nullptr) || (f != nullptr && f->curBuild != nullptr) ||
				(u->commandAI != nullptr && !u->commandAI->commandQue.empty());
			if (busy) ids.push_back(u->id);
		}
		for (const int id : ids) {   // the list is collected first: a stop can destroy the unit being built
			CUnit* u = Doors::Unit(id);
			if (u != nullptr) Doors::Order(*u, CMD_STOP, {});
		}
	}

	uint32_t SaveVersion() const override { return Core::Builders::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { state.Save(out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		return version == Core::Builders::SAVE_VERSION && state.Load(in);
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "Busy", LBusy);
		LuaPushRawNamedCFunc(L, "SetFactoryDefs", LSetFactoryDefs);
		LuaPushRawNamedCFunc(L, "UnderwaterLocked", LUnderwaterLocked);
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

	static int LUnderwaterLocked(lua_State* L) {
		Builders* r = SyncedSelf(L);
		if (r == nullptr) return 0;
		CUnit* u = Doors::Unit(luaL_checkint(L, 1));
		const bool locked = (u != nullptr) && LockedNow(r->Flagged(u->unitDef->id), *u);
		lua_pushboolean(L, locked);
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

	bool Flagged(int d) const { return d >= 0 && d < static_cast<int>(underwaterDef.size()) && underwaterDef[d] != 0; }

	// the movement layer (CSupComGroundMoveType::GetLayerName), as KT1TargetingWorld maps it; a unit with
	// no such move type, or a name it does not return today, is Unknown (no lock by itself)
	static CB::Layer LayerOf(const CUnit& u) {
		const auto* mt = dynamic_cast<const CSupComGroundMoveType*>(u.moveType);
		if (mt == nullptr) return CB::Layer::Unknown;
		const char* name = mt->GetLayerName();
		if (std::strcmp(name, "seabed") == 0) return CB::Layer::Seabed;
		if (std::strcmp(name, "water") == 0) return CB::Layer::Water;
		if (std::strcmp(name, "sub") == 0) return CB::Layer::Sub;
		if (std::strcmp(name, "land") == 0) return CB::Layer::Land;
		return CB::Layer::Unknown;
	}

	static bool LockedNow(bool flagged, const CUnit& u) { return CB::Locked(flagged, LayerOf(u)); }

	Core::Builders::State state;    // per def id: the gadget's isFactoryDef (saved)
	std::vector<char> underwaterDef;   // per def id: kt1_builders_underwater_build_lock (read in Start, not saved)
	bool anyUnderwater = false;
	std::vector<int> ids;           // scratch (not state: cleared before each use)
};

} // namespace

KT1_REGISTER_SYSTEM(Builders, 700, Builders)

} // namespace KT1
