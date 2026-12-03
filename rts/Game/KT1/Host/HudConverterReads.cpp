/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "HudConverterReads.h"

#include "Game/GlobalUnsynced.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/EventClient.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1 {
namespace {

namespace Panel = Core::HudConverter;

std::string_view Custom(const UnitDef& def, const char* key) {
	const auto it = def.customParams.find(key);
	return it == def.customParams.end() ? std::string_view{} : std::string_view(it->second);
}

bool IsConverter(const UnitDef* def) {
	return def != nullptr && Panel::IsConverter(Custom(*def, "converter"), Custom(*def, "eco_code"));
}

const UnitDef* ReadDef(lua_State* L, const CUnit* unit) {
	if (unit == nullptr) return nullptr;
	if (LuaUtils::IsAllyUnit(L, unit)) return unit->unitDef;
	if (CLuaHandle::GetHandleReadAllyTeam(L) < 0 || !LuaUtils::IsUnitVisible(L, unit) || !LuaUtils::IsUnitTyped(L, unit))
		return nullptr;
	return LuaUtils::EffectiveUnitDef(L, unit);
}

std::optional<Panel::Sample> ReadUnit(lua_State* L, int id) {
	const auto* unit = unitHandler.GetUnit(id);
	const auto* def = ReadDef(L, unit);
	if (!IsConverter(def)) return std::nullopt;

	Panel::Sample out;
	if (LuaUtils::IsUnitInLos(L, unit)) out.buildProgress = unit->buildProgress;
	if (!(out.buildProgress >= 1.0f)) return std::nullopt;
	if (LuaUtils::IsAllyUnit(L, unit)) {
		out.active = unit->activated;
		out.used = unit->resourcesUse.energy;
		out.made = unit->resourcesMake.metal;
	}
	out.nominalUpkeep = def->upkeep.energy;
	if (const auto text = Custom(*def, "energy_upkeep"); !text.empty()) {
		// Use the vendored Lua number conversion, including its float precision and
		// rejection of trailing characters, without calling a Lua function.
		lua_pushlstring(L, text.data(), text.size());
		out.customUpkeep = lua_tonumber(L, -1);
		lua_pop(L, 1);
	}
	return out;
}

} // namespace

void TrackHudConverter(Panel::Tracker& tracker, int id, int defID, int team) {
	if (!tracker.TracksTeam(team)) return;
	tracker.Add(id, team, IsConverter(unitDefHandler->GetUnitDefByID(defID)));
}

std::optional<ViewedHudConverters> ReadHudConverters(lua_State* L, Panel::Tracker& tracker) {
	if (gu == nullptr) return std::nullopt;
	const int team = gu->myTeam;
	if (tracker.BeginTeam(team) && teamHandler.IsValidTeam(team)
		&& CLuaHandle::GetHandleReadAllyTeam(L) != CEventClient::NoAccessTeam) {
		for (const auto* unit: unitHandler.GetUnitsByTeam(team))
			tracker.Add(unit->id, team, IsConverter(ReadDef(L, unit)));
	}
	return ViewedHudConverters{tracker.Read([L](int id) { return ReadUnit(L, id); }), gu->spectating};
}

} // namespace KT1
