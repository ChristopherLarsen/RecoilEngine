/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Placement, LUA-FREE S28 step 7: map_props.lua's call-ins (game-build code/LuaRules/Gadgets/map_props.lua; REQ
// MAP-001 v4 R1, R1b, R2) at its layer, and GG.Placement's functions and fields (Snap, Check, SiteClearing, watched,
// lastOccupant) for the Lua readers that stay. Every engine write asks Check::MayWrite (none in check mode); the Lua
// functions only read, apart from the inputs PaysFeatureEnergy hands in.

#include "PlacementAdapter.h"

#include "Game/KT1/Host/Check.h"
#include "Lua/LuaUtils.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureDefHandler.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1::PlacementImpl {
namespace {

// the Lua arguments of the functions below, from 1
constexpr int LA_2 = 2;   // DESIGN: second argument
constexpr int LA_3 = 3;   // DESIGN
constexpr int LA_4 = 4;   // DESIGN
constexpr int LA_5 = 5;   // DESIGN
constexpr int LA_6 = 6;   // DESIGN
constexpr int LA_7 = 7;   // DESIGN
constexpr int LA_8 = 8;   // DESIGN
constexpr int LA_9 = 9;   // DESIGN
constexpr int SITE_FIELDS = 7;   // DESIGN: a watched site's fields (def, x, z, facing, tag, refused, building)

// map_props: customParams.fixed_prop == "1" (MAP-001 v4 R1)
bool Fixed(const FeatureDef& fd) {
	const auto it = fd.customParams.find("fixed_prop");
	return it != fd.customParams.end() && it->second == "1";
}

} // namespace

// ---------------------------------------------------------------------- map_props (MAP-001 v4 R1, R2)
// AllowCommand(unitID, unitDefID, teamID, cmdID, cmdParams, ...): a reclaim order on a fixed prop is refused unless it is
// the site's clearing (placement's AllowCommand at layer -15 has already recorded a reclaim given by hand); one on a prop
// with energy and no mass is refused until the economy pays feature energy
bool PlacementRule::PropCommand(lua_State* L, int first) {
	const int unit = luaL_checkint(L, first);
	const int at = first + ARG_PARAMS;
	if (luaL_checkint(L, first + ARG_CMD) != CMD_RECLAIM || !lua_istable(L, at) || lua_objlen(L, at) != 1) return true;
	lua_rawgeti(L, at, 1);
	const float p = lua_isnumber(L, -1) ? lua_tofloat(L, -1) : -1.0f;
	lua_pop(L, 1);
	const float maxUnits = static_cast<float>(unitHandler.MaxUnits());
	if (p < maxUnits) return true;
	const int feature = static_cast<int>(p - maxUnits);
	bool allow = true;
	const CFeature* f = featureHandler.GetFeature(feature);
	if (f != nullptr && f->def != nullptr) {
		const FeatureDef& fd = *f->def;
		const bool fixed = Fixed(fd);
		const CUnit* b = fixed ? unitHandler.GetUnit(unit) : nullptr;
		const bool clearing = b != nullptr && SiteClearing(*b, *f);
		const P::PropOrder o = P::PropReclaim(fixed, fd.cost.metal, fd.cost.energy, clearing, placementState.paysFeatureEnergy);
		allow = o == P::PropOrder::ALLOW;
		if (!allow && Check::MayWrite()) {
			if (o == P::PropOrder::FIXED) ++placementState.propFixed;
			else ++placementState.propEnergyOnly;
		}
	}
	if (Check::InCheck(NAME)) Check::Native(NAME, "PropCommand", unit, feature, 0, allow ? 1.0f : 0.0f);
	return allow;
}

// AllowFeatureBuildStep(builderID, builderTeam, featureID, featureDefID, part): a reclaim step on a fixed prop with nothing in
// it would hang in game_eco (nothing to take): the prop goes at once, with no yield (R1b)
bool PlacementRule::PropStep(lua_State* L, int first) {
	const int builder = luaL_checkint(L, first);
	const int feature = luaL_checkint(L, first + ARG_TEAM);
	const FeatureDef* fd = featureDefHandler->GetFeatureDefByID(luaL_checkint(L, first + ARG_CMD));
	bool allow = true;
	if (fd != nullptr && P::PropStepDestroys(Fixed(*fd), fd->cost.metal, fd->cost.energy, luaL_checkfloat(L, first + ARG_PARAMS))) {
		allow = false;
		CFeature* f = featureHandler.GetFeature(feature);
		if (f != nullptr && Check::MayWrite()) featureHandler.DeleteFeature(f);   // KT1 lint: allow direct-write MayWrite is asked (as Spring.DestroyFeature)
	}
	if (Check::InCheck(NAME)) Check::Native(NAME, "PropStep", builder, feature, 0, allow ? 1.0f : 0.0f);
	return allow;
}

// ---------------------------------------------------------------------- GG.Placement (step 7)
// Snap(unitDefID, x, z, facing) -> x, z
int PlacementRule::LSnap(lua_State* L) {
	PlacementRule* r = Self(L);
	if (r == nullptr) return 0;
	const int def = luaL_checkint(L, 1);
	if (r->Def(def) == nullptr) return luaL_error(L, "Spring.KT1.Placement.Snap: unknown unit def %d", def);
	float bx = 0, bz = 0;
	r->Snap(def, luaL_checkfloat(L, LA_2), luaL_checkfloat(L, LA_3), luaL_optint(L, LA_4, 0), bx, bz);
	lua_pushnumber(L, bx);
	lua_pushnumber(L, bz);
	return 2;   // KT1 lint: allow number-label x and z
}

// Check(team, unitDefID, x, y, z, facing, builderID, known) -> nil (allowed) or the reason text; y is not read (as the Lua);
// a def that is not a structure's, an unknown one included, is nil (the Lua's isStructure test)
int PlacementRule::LCheck(lua_State* L) {
	PlacementRule* r = Self(L);
	if (r == nullptr) return 0;
	const int def = luaL_checkint(L, LA_2);
	if (!r->IsStructure(def)) return 0;
	const int team = lua_isnumber(L, 1) ? lua_toint(L, 1) : -1;
	if (team >= 0 && !teamHandler.IsValidTeam(team)) return luaL_error(L, "Spring.KT1.Placement.Check: unknown team %d", team);
	const CUnit* builder = lua_isnumber(L, LA_7) ? unitHandler.GetUnit(lua_toint(L, LA_7)) : nullptr;
	const P::Reason why = r->Check(team, def, luaL_checkfloat(L, LA_3), luaL_checkfloat(L, LA_5), luaL_optint(L, LA_6, 0), builder,
		lua_toboolean(L, LA_8) != 0);
	// a ninth argument true: the player's placement check, which another builder's queued site also refuses (BLD-001 v13 R2)
	const int self = builder != nullptr ? builder->id : -1;
	if (why == P::Reason::NONE && team >= 0 && lua_toboolean(L, LA_9) != 0 &&
		r->QueuedOver(def, luaL_checkfloat(L, LA_3), luaL_checkfloat(L, LA_5), luaL_optint(L, LA_6, 0), team, [self](int id) { return id == self; }) != nullptr)
		lua_pushstring(L, P::ReasonText(P::Reason::OVERLAPS));
	else if (why == P::Reason::NONE) lua_pushnil(L);
	else lua_pushstring(L, P::ReasonText(why));
	return 1;
}

// SiteClearing(builderID, featureID) -> bool: the builder's reclaim of the prop is its next site's clearing
int PlacementRule::LSiteClearing(lua_State* L) {
	PlacementRule* r = Self(L);
	if (r == nullptr) return 0;
	const CUnit* b = unitHandler.GetUnit(luaL_checkint(L, 1));
	const CFeature* f = featureHandler.GetFeature(luaL_checkint(L, LA_2));
	lua_pushboolean(L, b != nullptr && f != nullptr && r->SiteClearing(*b, *f));
	return 1;
}

// Watched() -> { [builderID] = false | { def, x, z, facing, tag, refused, building } }, a copy (fields as the Lua's)
int PlacementRule::LWatched(lua_State* L) {
	PlacementRule* r = Self(L);
	if (r == nullptr) return 0;
	lua_createtable(L, 0, static_cast<int>(r->placementState.watched.size()));
	for (const auto& [id, s] : r->placementState.watched) {
		if (!s) {
			lua_pushboolean(L, false);
		} else {
			lua_createtable(L, 0, SITE_FIELDS);
			LuaPushNamedNumber(L, "def", s->def);
			LuaPushNamedNumber(L, "x", s->x);
			LuaPushNamedNumber(L, "z", s->z);
			LuaPushNamedNumber(L, "facing", s->facing);
			LuaPushNamedNumber(L, "tag", s->tag);
			if (s->refused) LuaPushNamedBool(L, "refused", true);
			if (s->building >= 0) LuaPushNamedNumber(L, "building", s->building);
		}
		lua_rawseti(L, -2, id);
	}
	return 1;
}

// LastOccupant() -> unitID or nil: the last structure found in the way of a site
int PlacementRule::LLastOccupant(lua_State* L) {
	PlacementRule* r = Self(L);
	if (r == nullptr || r->placementState.lastOccupant < 0) return 0;
	lua_pushnumber(L, r->placementState.lastOccupant);
	return 1;
}

// PaysFeatureEnergy(bool): GG.Eco.paysFeatureEnergy, read by map_props' energy-only guard (an input: taken in check mode too)
int PlacementRule::LPaysFeatureEnergy(lua_State* L) {
	PlacementRule* r = Self(L);
	if (r == nullptr) return 0;
	r->placementState.paysFeatureEnergy = lua_toboolean(L, 1) != 0;
	r->placementState.propsHanded = true;
	return 0;
}

// PropRefusals() -> fixed, energy_only: map_props' refusal counts
int PlacementRule::LPropRefusals(lua_State* L) {
	PlacementRule* r = Self(L);
	if (r == nullptr) return 0;
	lua_pushnumber(L, r->placementState.propFixed);
	lua_pushnumber(L, r->placementState.propEnergyOnly);
	return 2;   // KT1 lint: allow number-label fixed and energy_only
}

} // namespace KT1::PlacementImpl
