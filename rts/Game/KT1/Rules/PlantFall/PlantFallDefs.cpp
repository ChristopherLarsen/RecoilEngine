/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule PlantFall: its values and plants, and its pass among the gadgets.
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <map>
#include <string>
#include <tuple>
#include <vector>

#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Rules/Common/StepKey.h"
#include "Game/KT1/Rules/PlantFall/PlantFallRule.h"
#include "Game/KT1/Rules/Plants/PlantsApi.h"
#include "Lua/LuaParser.h"
#include "Rendering/Models/3DModel.hpp"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Features/FeatureDefHandler.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "System/SpringMath.h"
#include "System/TimeProfiler.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1 {

namespace PF = Core::PlantFall;

namespace {
// the json keys, the same as the .lua table's (recheck 02-057: the default reader read none of them)
struct PFConfig {
	float sinkLow = 0, sinkHigh = 0, fireLow = 0, fireHigh = 0, removeS = 0, spread = 0, depth = 0, tip = 0;
	float accel = 0, spring = 0, damp = 0, uproot = 0;
	int singles = 0, sinkEvery = 1, blockShots = 0;
	float sinkEveryS = 0;
	float damageIgnite = 0, fireIgnite = 0, nukeIgnite = 0, burningCap = 0, burnLow = 0, burnHigh = 0;
	float fellFraction = 0, fellChance = 0, fellFarSq = 0, deathFellRadius = 0;
	std::string forceTypes, fireTypes, nukeTypes;
	template<class S> void Describe(S& s) {
		s.Field("sink_low_s", sinkLow); s.Field("sink_high_s", sinkHigh);
		s.Field("no_fire_low_s", fireLow); s.Field("no_fire_high_s", fireHigh);
		s.Field("remove_s", removeS); s.Field("spread", spread); s.Field("depth", depth); s.Field("tip", tip);
		s.Field("fall_accel", accel); s.Field("fall_spring", spring); s.Field("fall_damp", damp); s.Field("uproot", uproot);
		s.Field("singles", singles); s.Field("sink_every", sinkEvery); s.Field("sink_every_s", sinkEveryS); s.Field("standing_block_shots", blockShots);
		s.Field("damage_ignite_chance", damageIgnite); s.Field("fire_ignite_chance", fireIgnite); s.Field("nuke_ignite_chance", nukeIgnite);
		s.Field("burning_cap", burningCap); s.Field("burn_low_s", burnLow); s.Field("burn_high_s", burnHigh);
		s.Field("splash_fell_radius_fraction", fellFraction); s.Field("splash_fell_chance", fellChance);
		s.Field("splash_fell_far_sq_ratio", fellFarSq); s.Field("death_fell_radius_default", deathFellRadius);
		s.Field("force_types", forceTypes); s.Field("fire_types", fireTypes); s.Field("nuke_types", nukeTypes);
	}
};
}

Data::Report PlantFall::ReadConfig(std::string_view text, Data::Strictness strictness) {
	constexpr float FPS = static_cast<float>(GAME_SPEED);
	PF::Values& v = state.values;
	PFConfig c;
	c.accel = v.accel; c.spring = v.spring; c.damp = v.damp; c.uproot = v.uproot;
	const Data::Report report = Data::ParseInto(text, strictness, c);
	v.sinkLow = c.sinkLow; v.sinkHigh = c.sinkHigh; v.fireLow = c.fireLow; v.fireHigh = c.fireHigh;
	v.remove = math::floor(c.removeS * FPS + 0.5f);
	v.spread = c.spread; v.depth = c.depth; v.tip = c.tip;
	v.accel = c.accel; v.spring = c.spring; v.damp = c.damp; v.uproot = c.uproot;
	v.stepsPerSecond = FPS;
	v.singles = c.singles; v.sinkEvery = c.sinkEveryS > 0 ? Core::Rate::Every(c.sinkEveryS) : std::max(1, Core::Rate::Of30(c.sinkEvery)); v.blockShots = c.blockShots;
	v.damageIgnite = c.damageIgnite; v.fireIgnite = c.fireIgnite; v.nukeIgnite = c.nukeIgnite;
	v.burningCap = c.burningCap; v.burnLow = c.burnLow; v.burnHigh = c.burnHigh;
	v.fellFraction = c.fellFraction; v.fellChance = c.fellChance; v.fellFarSq = c.fellFarSq; v.deathFellRadius = c.deathFellRadius;
	kinds.clear();
	const std::pair<const std::string*, PF::DamageKind> LISTS[] = {{&c.forceTypes, PF::FORCE}, {&c.fireTypes, PF::FIRE}, {&c.nukeTypes, PF::NUKE}};
	for (const auto& [list, kind] : LISTS) {
		size_t at = 0;
		while (at <= list->size()) {
			const size_t end = std::min(list->find(',', at), list->size());
			if (end > at) kinds[list->substr(at, end - at)] = kind;
			at = end + 1;
		}
	}
	return report;
}

void PlantFall::LoadConfig(const LuaTable& t) {
	constexpr float FPS = static_cast<float>(GAME_SPEED);
	PF::Values& v = state.values;
	v.sinkLow = t.GetFloat("sink_low_s", 0);
	v.sinkHigh = t.GetFloat("sink_high_s", 0);
	v.fireLow = t.GetFloat("no_fire_low_s", 0);
	v.fireHigh = t.GetFloat("no_fire_high_s", 0);
	v.remove = math::floor(t.GetFloat("remove_s", 0) * FPS + 0.5f);   // DESIGN: to the nearest step
	v.spread = t.GetFloat("spread", 0);
	v.depth = t.GetFloat("depth", 0);
	v.tip = t.GetFloat("tip", 0);
	v.accel = t.GetFloat("fall_accel", v.accel);   // 16-053: the swing
	v.spring = t.GetFloat("fall_spring", v.spring);
	v.damp = t.GetFloat("fall_damp", v.damp);
	v.uproot = t.GetFloat("uproot", v.uproot);
	v.stepsPerSecond = FPS;
	v.singles = t.GetInt("singles", 0);
	v.sinkEvery = std::max(1, StepKey(t, "sink_every_s", "sink_every", 1));
	v.blockShots = t.GetInt("standing_block_shots", 0);   // R7
	v.damageIgnite = t.GetFloat("damage_ignite_chance", 0);   // R5a
	v.fireIgnite = t.GetFloat("fire_ignite_chance", 0);
	v.nukeIgnite = t.GetFloat("nuke_ignite_chance", 0);
	v.burningCap = t.GetFloat("burning_cap", 0);              // 0: no cap
	v.burnLow = t.GetFloat("burn_low_s", 0);
	v.burnHigh = t.GetFloat("burn_high_s", 0);
	v.fellFraction = t.GetFloat("splash_fell_radius_fraction", 0);   // R3b
	v.fellChance = t.GetFloat("splash_fell_chance", 0);
	v.fellFarSq = t.GetFloat("splash_fell_far_sq_ratio", 0);
	v.deathFellRadius = t.GetFloat("death_fell_radius_default", 0);
	kinds.clear();
	const std::pair<const char*, PF::DamageKind> LISTS[] = {{"force_types", PF::FORCE}, {"fire_types", PF::FIRE}, {"nuke_types", PF::NUKE}};
	for (const auto& [key, kind] : LISTS) {   // comma lists of damage_type values
		const std::string list = t.GetString(key, "");
		size_t at = 0;
		while (at <= list.size()) {
			const size_t end = std::min(list.find(',', at), list.size());
			if (end > at) kinds[list.substr(at, end - at)] = kind;
			at = end + 1;
		}
	}
}

void PlantFall::BuildDefs() {
	std::vector<std::tuple<int, std::string, int32_t, std::string>> singles;   // trees after bushes, then by name; the def; its biome
	for (const FeatureDef& fd : featureDefHandler->GetFeatureDefsVec()) {
		if (fd.id <= 0) continue;
		const bool single = DefParams::Is(fd, "prop_class", "knockable_single");
		if (!single && !DefParams::Is(fd, "prop_class", "knockable_cluster")) continue;
		const std::string biome = DefParams::Text(fd, "ta_biome");
		fd.LoadModel();   // now: a cluster's single plants are first made in the middle of a match
		state.defs[fd.id] = {single ? 1 : PF::CLUSTER, biome};
		if (single) singles.emplace_back(DefParams::Is(fd, "ta_kind", "bush") ? 0 : 1, fd.name, fd.id, biome);
	}
	std::sort(singles.begin(), singles.end());
	std::map<std::string, std::vector<int32_t>> byBiome;
	state.anySingles.clear();
	for (const auto& [tree, name, id, biome] : singles) {
		byBiome[biome].push_back(id);
		state.anySingles.push_back(id);
	}
	for (const auto& [biome, list] : byBiome) state.SetSingles(biome, list);
}

void PlantFall::LuaPasses(std::vector<LuaPass>& out) const {
	out.push_back({"Map plants", 5, {"GameFrame", "FeatureCreated", "FeatureDestroyed", "FeaturePreDamaged"}, {}, {}});   // DESIGN: the gadget layer
}
void PlantFall::RunPass(const std::string&, int frame) {
	ScopedTimer t(hashString("KT1::PlantFall"));
	if (!mapSeen) {   // 02-049: the map's own plants were made before this rule was set up; register each once (R7)
		mapSeen = true;
		const std::vector<int> ids(featureHandler.GetActiveFeatureIDs().begin(), featureHandler.GetActiveFeatureIDs().end());
		for (const int id : ids) Created(id);
	}
	Frame(frame, PlantsApi::Active() ? PlantsApi::TakePlants() : std::vector<int32_t>());
}
bool PlantFall::PassPropBlow(const std::string&, Blow& blow) {
	if (!Hit(blow.unit, blow.def)) return true;
	Damaged(blow.unit, blow.weapon, gs->GetLuaSimFrame());
	blow.damage = blow.push = 0;
	return true;
}
int PlantFall::PassCallIn(const std::string&, const std::string& callin, lua_State* L, int first) {
	const int32_t feature = lua_toint(L, first);
	if (callin == "FeatureCreated") Created(feature);
	if (callin == "FeatureDestroyed") state.Forget(feature);
	if (callin != "FeaturePreDamaged" || !Hit(feature, lua_toint(L, first + 1))) return 0;
	Damaged(feature, lua_isnumber(L, first + 4) ? lua_toint(L, first + 4) : -1, gs->GetLuaSimFrame());   // (fid, fdef, team, damage, weaponDef, ...)
	lua_pushnumber(L, 0);
	lua_pushnumber(L, 0);
	return 2;   // DESIGN: the values pushed: no damage, no impulse
}

} // namespace KT1
