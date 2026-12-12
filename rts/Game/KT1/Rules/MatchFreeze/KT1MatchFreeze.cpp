/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: MatchFreeze (version 1; LUA-FREE S27). Game over stops the match (owner 2026-11-11), the same for every player and in replays.
//   F1 every unit stops: its orders are cleared, it is held where it is (air included), velocity 0;
//   F2 no shot: weapons reload for ever, no weapon target, projectiles in flight are removed;
//   F3 no damage to units and features;
//   F4 no work: commands, unit creation, build, reclaim and capture steps are refused;
//   F5 no economy: each army's stores are held at what they were;
//   F6 the clock stops: game rules param mch_frozen_frame (the HUD clock shows it).
//
// Replaces:   LuaRules/Gadgets/mch_freeze.lua
// Switch:     mod option kt1_matchfreeze (default off)
// Config:     none
// Timer:      KT1::MatchFreeze
// Lua:        Spring.KT1.MatchFreeze (synced): Freeze() -> bool, At() -> step or nil
// Synced:     yes; saved (Persist::Saved)
//
// Differences from the Lua: the refusals are asked before every Lua gadget and the engine's other rules.
// KT1 lint: allow direct-write the gadget's writes; the rule has no check mode

#include "Sim/Units/BuildInfo.h"
#include <algorithm>
#include <string>
#include <vector>

#include "Game/KT1/Core/MatchFreeze/FreezeState.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Host/AllowChain.h"
#include "Game/KT1/Host/Phases.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/MatchFreeze/MatchFreezeApi.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Map/ReadMap.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Projectiles/Projectile.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/Unit.h"
#include "Sim/Weapons/Weapon.h"
#include "System/Log/ILog.h"

namespace KT1 {

namespace NS = Core::MatchFreeze;

namespace {

constexpr const char* NAME = "MatchFreeze";
constexpr int FIRST = -1000;                  // DESIGN: the gadget's layer, before every other
constexpr int FOREVER = 0x40000000;            // DESIGN (mch_freeze.lua): a reload step that never comes

class MatchFreeze : public Rule {
public:
	MatchFreeze() : Rule({NAME, 1, true, "LuaRules/Gadgets/mch_freeze.lua", false, false, true, Core::Registry::Persist::Saved}) {}

	void Start() override {
		AllowChain::AddCommand(NAME, FIRST, [this](const CUnit*, const Command&, int, bool, bool, Faked) { return !state.Frozen(); });
		AllowChain::AddUnitCreation(NAME, FIRST, [this](const UnitDef*, const CUnit*, const BuildInfo*, bool&, Faked) { return !state.Frozen(); });
		AllowChain::AddBuildStep(NAME, FIRST, [this](const CUnit*, const CUnit*, float, Faked) { return !state.Frozen(); });
		AllowChain::AddCaptureStep(NAME, FIRST, [this](const CUnit*, const CUnit*, float, Faked) { return !state.Frozen(); });
		AllowChain::AddFeatureBuildStep(NAME, FIRST, [this](const CUnit*, const CFeature*, float, Faked) { return !state.Frozen(); });
		AllowChain::AddWeaponTarget(NAME, FIRST, [this](unsigned, unsigned, unsigned, unsigned, float*, Faked) { return !state.Frozen(); });
		AllowChain::AddPreDamage(NAME, FIRST, [this](const PreDamage&, float& damage, float& impulse, Faked) {
			if (!state.Frozen()) return;
			damage = 0;
			impulse = 0;
		});
		Phases::Add(NAME, Core::SimHost::Phase::FrameStart, FIRST, 0, [this](const SimContext&) { Hold(); });
	}
	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "Freeze", LFreeze);
		LuaPushRawNamedCFunc(L, "At", LAt);
	}
	uint32_t SaveVersion() const override { return NS::SAVE_VERSION; }
	void Save(Core::Registry::Writer& w) const override {
		NS::State copy = state;
		Core::Registry::WalkOut a(w);
		a(copy);
	}
	bool Load(Core::Registry::Reader& r, uint32_t version) override {
		if (version != NS::SAVE_VERSION) return false;
		Core::Registry::WalkIn a(r);
		a(state);
		return a.Ok();
	}
	static MatchFreeze* Find() {
		Rule* r = Registry::Get().Find(NAME);
		return (r != nullptr && r->SwitchMode() == Mode::On) ? static_cast<MatchFreeze*>(r) : nullptr;
	}
	bool Frozen() const { return state.Frozen(); }

private:
	static void Stop(CUnit& u) {                                                // F1, F2
		Doors::Order(u, CMD_STOP, {});
		u.EnableScriptMoveType();
		u.SetVelocityAndSpeed(ZeroVector);
		for (CWeapon* w : u.weapons) w->reloadStatus = FOREVER;
	}
public:
	bool Freeze() {
		if (state.Frozen()) return false;
		std::vector<int32_t> units = Doors::AllUnits();
		std::sort(units.begin(), units.end());
		for (const int32_t id : units) if (CUnit* u = Doors::Unit(id)) Stop(*u);   // before the refusals: the STOP passes
		state.at = gs->GetLuaSimFrame();
		Doors::GameParam("mch_frozen_frame", static_cast<float>(state.at), Doors::PUBLIC);
		std::vector<int32_t> shots;                                              // F2
		{
			QuadFieldQuery q;
			quadField.GetProjectilesExact(q, float3(0, 0, 0), float3(static_cast<float>(mapDims.mapx * SQUARE_SIZE), 0, static_cast<float>(mapDims.mapy * SQUARE_SIZE)));
			for (const CProjectile* p : *q.projectiles) if (p->weapon || p->piece) shots.push_back(p->id);
		}
		std::sort(shots.begin(), shots.end());
		for (const int32_t id : shots) if (CProjectile* p = projectileHandler.GetProjectileBySyncedID(id)) p->Delete();
		for (int32_t t = 0; t < teamHandler.ActiveTeams(); ++t) {                // F5
			const CTeam* team = teamHandler.Team(t);
			state.stores[t] = {team->res.metal, team->res.energy};
		}
		LOG("[MCH] match frozen at frame %d", state.at);
		return true;
	}
private:
	void Hold() {                                                               // F5
		for (const auto& [t, s] : state.stores) {
			CTeam* team = teamHandler.Team(t);
			team->res.metal = std::min<float>(team->resStorage.metal, std::max(0.0f, s.metal));
			team->res.energy = std::min<float>(team->resStorage.energy, std::max(0.0f, s.energy));
		}
	}
	static MatchFreeze* Self(lua_State* L) {
		MatchFreeze* r = CLuaHandle::GetHandleSynced(L) ? Find() : nullptr;
		if (r == nullptr) luaL_error(L, "KT1.MatchFreeze is off or not asked by synced code");
		return r;
	}
	static int LFreeze(lua_State* L) {
		lua_pushboolean(L, Self(L)->Freeze());
		return 1;
	}
	static int LAt(lua_State* L) {
		const MatchFreeze* r = Self(L);
		if (!r->state.Frozen()) return 0;
		lua_pushnumber(L, static_cast<float>(r->state.at));
		return 1;
	}

	NS::State state;
};

} // namespace

bool MatchFreezeApi::Frozen() {
	const MatchFreeze* r = MatchFreeze::Find();
	return r != nullptr && r->Frozen();
}

bool MatchFreezeApi::Freeze() {
	MatchFreeze* r = MatchFreeze::Find();
	return r != nullptr && r->Freeze();
}

// ORDER: 4835, FrameStart first (-1000): the stores are held before anything of the step
KT1_REGISTER_SYSTEM(MatchFreeze, 4835, MatchFreeze)

} // namespace KT1
