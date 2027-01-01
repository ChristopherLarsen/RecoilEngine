/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "HudMarks.h"
#include "HudMatchReads.h"

#include "Game/KT1/Core/HudMarks/MarkSize.h"

#include <limits>
#include "Fakes.h"

#include "Game/Camera.h"
#include "Game/GameHelper.h"
#include "Game/GlobalUnsynced.h"
#include "Game/UI/KeyCodes.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Rendering/Units/SupComGhosts.h"
#include "Map/ReadMap.h"
#include "Rendering/Models/3DModel.hpp"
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
const CUnit* BracketUnit(lua_State* L, int id) {
	const auto* u = Unit(id);
	if (!u || u->isDead || u->noDraw || u->IsInVoid() || u->GetIsIcon()) return nullptr;
	// drawPos is exact. A radar-only contact must never reveal that transform.
	const int ally = CLuaHandle::GetHandleReadAllyTeam(L);
	const bool seen = ally < 0 ? CLuaHandle::GetHandleFullRead(L) : LuaUtils::IsUnitInLos(L, u);
	return seen && !Fakes::Is(u) ? u : nullptr;
}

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

bool GhostStands(lua_State* L, int id, int def) {
	const int ally = CLuaHandle::GetHandleReadAllyTeam(L);
	if (ally < 0) return false;
	if (const auto* u = Unit(id); u != nullptr && !u->isDead) return u->unitDef->id == def && (u->losStatus[ally] & LOS_PREVLOS) != 0;
	return SupComGhosts::HasDead(ally, id);
}

Size Half(int id) {
	const auto* def = unitDefHandler->GetUnitDefByID(id);
	return def == nullptr ? Size{} : Size{static_cast<float>(def->xsize) * HALF_SQUARE, static_cast<float>(def->zsize) * HALF_SQUARE};
}

Relation RelationOf(lua_State* L, int id) {
	const auto* unit = BracketUnit(L, id);
	if (!unit) return Relation::None;
	if (unit->team == gu->myTeam) return Relation::Own;
	if (unit->team == teamHandler.GaiaTeamID() || HudMatch::IsOne(HudMatch::TeamParam(L, unit->team, "mch_civilian"))) return Relation::Neutral;
	return teamHandler.AlliedTeams(gu->myTeam, unit->team) ? Relation::Allied : Relation::Enemy;   // 15-006
}
std::optional<HudUnits::Spot> BracketPlace(lua_State* L, int id) {
	const auto* unit = BracketUnit(L, id);
	if (!unit) return std::nullopt;
	const auto& p = unit->drawPos;
	return HudUnits::Spot{p.x, p.y, p.z};
}
float ReticleFloor(lua_State* L, int id) {
	const auto* unit = BracketUnit(L, id);
	if (!unit) return -std::numeric_limits<float>::infinity();
	const float bottom = unit->drawPos.y + (unit->model != nullptr ? unit->model->mins.y : 0.0f);
	// DESIGN (owner 2026-12-19): ships and other floaters mark the waterline, never the sea floor under them
	const bool afloat = !unit->IsUnderWater() && (unit->unitDef->floatOnWater || unit->IsInWater());
	return afloat ? std::max(bottom, 0.0f) : bottom;
}
float PixelWidth(const HudUnits::Spot& at) {
	return std::max(0.0f, camera->ProjectedDistance(float3(at.x, at.y, at.z)) * camera->GetLPPScale());
}
bool OnScreen(lua_State* L, int id, float radius) {
	const auto* unit = Unit(id);
	if (unit == nullptr) return false;
	const int ally = CLuaHandle::GetHandleReadAllyTeam(L);
	const bool seen = ally < 0 ? CLuaHandle::GetHandleFullRead(L) : (unit->losStatus[ally] & LOS_INLOS) != 0;
	return seen && camera->InView(unit->drawMidPos, radius);
}
float ReticleHalf(int id) {
	const auto* unit = Unit(id);
	if (unit == nullptr) return 0.0f;
	Core::HudMarks::Drawn drawn;
	if (const auto* m = unit->model; m != nullptr) drawn = Core::HudMarks::DrawnOf({m->mins.x, m->mins.y, m->mins.z}, {m->maxs.x, m->maxs.y, m->maxs.z});
	const auto* def = unit->unitDef;
	return Core::HudMarks::ReticleHalf(drawn, def->IsImmobileUnit() ? static_cast<float>(std::max(def->xsize, def->zsize)) * HALF_SQUARE : 0.0f);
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
