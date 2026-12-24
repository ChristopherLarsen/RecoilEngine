/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Touches (version 1; LUA-FREE S23). Small unit and prop rules, each in its gadget's place:
//   Crushed props             trees and plants are crushed by units and stop no shot or ray (map_crush_props)
//   Trees knocked over        a contact found by the rule Plants fells a tree along the unit's way (mov_trees, MV-5)
//   Map options               the option for fewer scenery props, at the first step (game_mapopts; the hash is MatchOptions' Core)
//   Product release hold      a product is held while its factory plays the release (anm_hold, ANM-003 R3)
//   Structure picking volume  a structure is picked by its footprint and height (ui_pick_volume)
//
// Replaces:   LuaRules/Gadgets/map_crush_props.lua, mov_trees.lua, game_mapopts.lua, anm_hold.lua, ui_pick_volume.lua
// Switch:     mod option kt1_touches (default off)
// Config:     none
// Timer:      KT1::Touches
// Place:      H07 passes at layer 0 under the gadgets' names
// Synced:     yes; saved (Persist::Saved)
//
// Differences from the Lua: the map's own props are set at the first step (the Lua: when it loads) and not again after a load.
// KT1 lint: allow direct-write the gadgets' writes; the rule has no check mode
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <string>
#include <vector>

#include "Game/GameSetup.h"
#include "Game/KT1/Core/MatchOptions/MatchOptionsCore.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Core/Touches/TouchesState.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Plants/PlantsApi.h"
#include "Game/KT1/Rules/PlantFall/PlantFallRule.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptApi.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Log/ILog.h"
#include "System/Matrix44f.h"
#include "System/SpringMath.h"
#include "Game/KT1/Core/Common/Rate.h"

namespace KT1 {

namespace NS = Core::Touches;

namespace {

constexpr const char* NAME = "Touches";
constexpr const char* CRUSH = "Crushed props";
constexpr const char* TREES = "Trees knocked over";
constexpr const char* PROPS = "Map options";
constexpr const char* RELEASE = "Product release hold";
constexpr const char* PICK = "Structure picking volume";
constexpr int BOX = 2, HITSCAN = 1, AXIS = 0;   // DESIGN (ui_pick_volume.lua): the collision volume's kind, test and axis

CFeature* At(int32_t id) { return featureHandler.GetFeature(static_cast<unsigned>(id)); }
std::vector<int32_t> Features() {
	const auto& ids = featureHandler.GetActiveFeatureIDs();
	std::vector<int32_t> out(ids.begin(), ids.end());
	std::sort(out.begin(), out.end());
	return out;
}

class Touches : public Rule {
public:
	Touches() : Rule({NAME, 1, true, "LuaRules/Gadgets/map_crush_props.lua, mov_trees.lua, game_mapopts.lua, anm_hold.lua, ui_pick_volume.lua",
		false, false, true, Core::Registry::Persist::Saved}) {}

	void LuaPasses(std::vector<LuaPass>& out) const override {
		out.push_back({CRUSH, 0, {"GameFrame", "FeatureCreated"}});
		out.push_back({PROPS, 0, {}});
		out.push_back({RELEASE, 0, {"GameFrame", "UnitFromFactory"}});
		out.push_back({PICK, 0, {"UnitCreated"}});
		out.push_back({TREES, 0, {"GameFrame", "FeatureDestroyed"}});
	}
	void RunPass(const std::string& name, int frame) override {
		if (name == CRUSH) Begin();
		else if (name == PROPS) Thin(frame);
		else if (name == RELEASE) Release(frame);
		else if (name == TREES) Trees();
	}
	int PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) override {
		const int id = luaL_checkint(L, first);
		if (callin == "FeatureCreated") {
			if (CFeature* f = At(id)) Crushable(*f);
		} else if (callin == "FeatureDestroyed") {
			state.felled.erase(id);
		} else if (callin == "UnitCreated") {
			if (CUnit* u = Doors::Unit(id)) Pick(*u);
		} else if (callin == "UnitFromFactory") {
			constexpr int FACTORY = 3;   // DESIGN: the call-in's fourth argument
			CUnit* u = Doors::Unit(id);
			CUnit* fac = lua_isnumber(L, first + FACTORY) ? Doors::Unit(lua_toint(L, first + FACTORY)) : nullptr;
			if (u != nullptr && fac != nullptr) FromFactory(*u, *fac);
		}
		return 0;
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

private:
	// map_crush_props: blocking, solid to units, no shot and no ray, crushable
	static void Crushable(CFeature& f) {
		if (!f.def->collidable || PlantFall::Find() != nullptr) return;   // PlantFall owns the plant collision bits
		const auto it = f.def->customParams.find("prop_class");
		if (it == f.def->customParams.end() || (it->second != "knockable_single" && it->second != "knockable_cluster")) return;
		f.SetCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);
		f.Block();
		f.UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_PROJECTILES, false);
		f.UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_QUADMAPRAYS, false);
		f.crushable = true;
	}
	void Begin() {
		if (state.begun) return;
		state.begun = true;
		for (const int32_t id : Features()) if (CFeature* f = At(id)) Crushable(*f);
	}
	// game_mapopts
	void Thin(int frame) {
		if (frame != 1 || state.thinned) return;
		state.thinned = true;
		const auto& mod = CGameSetup::GetModOptions();
		const auto& map = CGameSetup::GetMapOptions();
		std::string choice = "dense";
		if (const auto it = mod.find("map_props"); it != mod.end()) choice = it->second.c_str();
		else if (const auto at = map.find("props"); at != map.end()) choice = at->second.c_str();
		const auto keep = Core::MatchOptions::PropsKeep(choice);
		if (keep >= 1) return;
		int before = 0, removed = 0;
		for (const int32_t id : Features()) {
			CFeature* f = At(id);
			if (f == nullptr || !Core::MatchOptions::IsScenery(f->def->name)) continue;
			before = before + 1;
			if (!Core::MatchOptions::PropRemoved(f->pos.x, f->pos.z, keep)) continue;
			featureHandler.DeleteFeature(f);
			removed = removed + 1;
		}
		LOG("[MAPOPT] props=%s: kept %d of %d scenery features", choice.c_str(), before - removed, before);
	}
	// anm_hold
	void FromFactory(CUnit& u, CUnit& fac) {
		const auto it = fac.unitDef->customParams.find("pm_desc");
		if (it == fac.unitDef->customParams.end() || it->second.find("a_prel=1") == std::string::npos) return;
		Doors::Param(fac, "anm_release", static_cast<float>(gs->GetLuaSimFrame()));
		u.EnableScriptMoveType();
		// PARITY: FactoryUnit.lua FinishBuildThread: a land unit stays on an air factory's pad until the FinishBuildLand clip has ended
		state.holds[u.id] = gs->GetLuaSimFrame() + std::max<int>(Core::Rate::Steps(NS::RELEASE_HOLD_S), UnitScripts::LetOut(fac, u));
	}
	void Release(int frame) {
		std::vector<int32_t> done = state.Due(frame);
		for (const auto& [id, until] : state.holds) if (Doors::Unit(id) == nullptr) done.push_back(id);
		for (const int32_t id : done) {
			if (CUnit* u = Doors::Unit(id)) u->DisableScriptMoveType();
			state.holds.erase(id);
		}
	}
	// ui_pick_volume
	static void Pick(CUnit& u) {
		if (u.unitDef->canmove || u.unitDef->canfly || Fakes::Is(&u)) return;
		const float3 size(static_cast<float>(u.unitDef->xsize * SQUARE_SIZE), u.height, static_cast<float>(u.unitDef->zsize * SQUARE_SIZE));
		u.selectionVolume.InitShape(size, ZeroVector, BOX, HITSCAN, AXIS);
	}
	// mov_trees: it lies, top toward the unit's way
	void Trees() {
		if (!PlantsApi::Active()) return;
		const std::vector<int32_t> ev = PlantsApi::TakeTrees();
		for (size_t i = 0; i + 1 < ev.size(); i += 2) {   // DESIGN: pairs of unit and feature
			CFeature* f = At(ev[i + 1]);
			const CUnit* u = Doors::Unit(ev[i]);
			if (f == nullptr || u == nullptr || state.felled.count(f->id) != 0) continue;
			state.felled[f->id] = true;
			f->modParams["tree_felled"].value.emplace<float>(1.0f);
			if (PlantFall* fall = PlantFall::Find()) {
				// One owner for direction, animation, collision and sinking.
				fall->Contact(u->pos.x, u->pos.z, f->id, gs->GetLuaSimFrame(), true);
				continue;
			}
			float3 angles;
			angles[CMatrix44f::ANGLE_P] = math::HALFPI;
			angles[CMatrix44f::ANGLE_Y] = math::atan2(u->speed.x, u->speed.z);
			angles[CMatrix44f::ANGLE_R] = 0;
			f->SetDirVectorsEuler(angles);
			f->UpdateTransform(f->pos, true);
			f->ClearCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);
			f->UnBlock();
			f->UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_PROJECTILES, false);   // 02-050: a felled tree stops no shot (proptree OnCollisionCheck = not Fallen)
			f->UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_QUADMAPRAYS, false);   // 02-050: nor a ray
		}
	}

	NS::State state;
};

} // namespace

// ORDER: 4840, no phase: H07 passes
KT1_REGISTER_SYSTEM(Touches, 4840, Touches)

} // namespace KT1
