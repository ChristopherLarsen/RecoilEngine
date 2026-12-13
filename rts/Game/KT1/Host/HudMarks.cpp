/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "HudMarks.h"

#include "Game/Camera.h"
#include "Game/GameHelper.h"
#include "Game/GlobalUnsynced.h"
#include "Game/UI/KeyCodes.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Map/ReadMap.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/BuildInfo.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Input/KeyInput.h"

namespace KT1::HudMarks {
namespace {

constexpr float SQUARE = 8.0f, HALF_SQUARE = 4.0f;   // REQ OUT-0001: elmos
const CUnit* Unit(int id) { return unitHandler.GetUnit(id); }

} // namespace

std::vector<Seen> Units(lua_State* L, bool (*wanted)(int def)) {
	std::vector<Seen> out;
	const int ally = CLuaHandle::GetHandleReadAllyTeam(L);
	const bool full = CLuaHandle::GetHandleFullRead(L);
	for (const auto* unit: unitHandler.GetActiveUnits()) {
		const bool allied = LuaUtils::IsAllyUnit(L, unit);
		if (!allied && !LuaUtils::IsUnitVisible(L, unit)) continue;
		const int def = allied ? unit->unitDef->id : LuaUtils::IsUnitTyped(L, unit) ? LuaUtils::EffectiveUnitDef(L, unit)->id : 0;
		if (def == 0 || !wanted(def)) continue;
		const float3 at = unit->pos + (allied ? float3() : unit->GetLuaErrorVector(ally, full));
		out.push_back({unit->id, def, unit->team, at.x, at.y, at.z, unit->allyteam == gu->myAllyTeam,
			teamHandler.AlliedTeams(unit->team, gu->myTeam), unit->buildProgress >= 1.0f});
	}
	return out;
}

Size Half(int id) {
	const auto* def = unitDefHandler->GetUnitDefByID(id);
	return def == nullptr ? Size{} : Size{static_cast<float>(def->xsize) * HALF_SQUARE, static_cast<float>(def->zsize) * HALF_SQUARE};
}

Relation RelationOf(lua_State* L, int id) {
	const auto* unit = Unit(id);
	if (unit == nullptr || (!LuaUtils::IsAllyUnit(L, unit) && !LuaUtils::IsUnitVisible(L, unit))) return Relation::None;
	if (unit->team == gu->myTeam) return Relation::Own;
	if (unit->team == teamHandler.GaiaTeamID()) return Relation::Neutral;
	return teamHandler.AlliedTeams(gu->myTeam, unit->team) ? Relation::Allied : Relation::Enemy;   // 15-006
}
bool InSight(lua_State* L, int id) {
	const auto* unit = Unit(id);
	return unit != nullptr && !unit->isDead && LuaUtils::IsUnitVisible(L, unit) && (unit->losStatus[gu->myAllyTeam] & LOS_INLOS) != 0;
}
bool Iconic(int id) {
	const auto* unit = Unit(id);
	return unit != nullptr && unit->GetIsIcon();
}
bool OnScreen(lua_State* L, int id, float radius) {
	const auto* unit = Unit(id);
	if (unit == nullptr) return false;
	const int ally = CLuaHandle::GetHandleReadAllyTeam(L);
	const bool seen = ally < 0 ? CLuaHandle::GetHandleFullRead(L) : (unit->losStatus[ally] & LOS_INLOS) != 0;
	return seen && camera->InView(unit->midPos, radius);
}
float SelectionSize(int id) {
	const auto* unit = Unit(id);
	if (unit == nullptr) return 0.0f;
	const float3 s = unit->selectionVolume.GetScales();
	return s.x > 0.0f ? std::max(s.x, s.z) : 0.0f;
}
float Radius(int id) {
	const auto* unit = Unit(id);
	return unit == nullptr ? HALF_SQUARE * HALF_SQUARE : unit->radius;
}

bool InView(float x, float y, float z, float radius) { return camera->InView(float3(x, y, z), radius); }
HudUnits::Spot BuildPos(int id, float x, float y, float z, int facing) {
	const auto* def = unitDefHandler->GetUnitDefByID(id);
	if (def == nullptr) return {x, y, z};
	const float3 at = CGameHelper::Pos2BuildPos({def, float3(x, y, z), facing}, false);
	return {at.x, at.y, at.z};
}
HudUnits::Spot CameraPos() {
	const float3& at = camera->GetPos();
	return {at.x, at.y, at.z};
}
Size Map() { return {static_cast<float>(mapDims.mapx) * SQUARE, static_cast<float>(mapDims.mapy) * SQUARE}; }
int KeyCode(const std::string& name) { return keyCodes.GetCode(name); }
bool KeyDown(int code) { return KeyInput::IsKeyPressed(code); }

} // namespace KT1::HudMarks
