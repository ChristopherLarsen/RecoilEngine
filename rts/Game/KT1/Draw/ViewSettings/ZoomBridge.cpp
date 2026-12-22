/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Spring.KT1.Zoom (ZoomBridge.h). Every call that writes is refused to synced Lua; synced code must not read either
// (PRF-002 R3/R6), so synced callers get nothing.

#include "ZoomBridge.h"

#include "ViewNow.h"
#include "ViewObjects.h"
#include "ViewShared.h"
#include "ZoomGatesApi.h"
#include "Game/Camera.h"
#include "Game/CameraHandler.h"
#include "Game/KT1/Core/ViewSettings/EffectDepth.h"
#include "Game/KT1/Host/Fakes.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Projectiles/ExplosionGenerator.h"
#include "Rendering/Units/SupComModelCutoff.h"
#include "Sim/Units/UnitHandler.h"

#include "Lua/LuaHandle.h"
#include "lib/lua/include/LuaInclude.h"
#include "Lua/LuaUtils.h"
#include "System/Config/ConfigHandler.h"

namespace KT1 {
namespace {

namespace View = Core::View;
using ViewSet::Shared;

constexpr float PERCENT = 100.0f;   // DESIGN: fraction to percent

bool Synced(lua_State* L) { return CLuaHandle::GetHandleSynced(L); }

int SettingInt(const std::string& key, int fallback) {
	return configHandler->IsSet(key) ? configHandler->GetInt(key) : fallback;
}

float SwitchLevel() {
	const View::ZoomSwitchConfig& z = Shared().config.zoom_switch;
	const int fallback = static_cast<int>(z.default_level * PERCENT + 0.5f);   // DESIGN: fraction to percent
	return View::ZoomSwitchLevel(z, static_cast<float>(SettingInt(z.setting, fallback)));
}

int LLevel(lua_State* L) {
	if (Synced(L)) return 0;
	lua_pushinteger(L, Shared().view.level);
	lua_pushnumber(L, Shared().view.distance);
	return 2;
}

int LWholeMap(lua_State* L) {
	if (Synced(L)) return 0;
	lua_pushboolean(L, Shared().view.wholeMap);
	return 1;
}

int LBounds(lua_State* L) {
	if (Synced(L)) return 0;
	lua_createtable(L, View::ZOOM_LEVELS - 1, 0);
	for (int i = 0; i < View::ZOOM_LEVELS - 1; ++i) {
		lua_pushnumber(L, Shared().config.bounds.upper[i]);
		lua_rawseti(L, -2, i + 1);
	}
	lua_pushinteger(L, View::ZOOM_LEVELS - 1);
	return 2;
}

int LChanges(lua_State* L) {
	if (Synced(L)) return 0;
	lua_pushnumber(L, Shared().view.changes);
	return 1;
}

int LGate(lua_State* L) {
	if (Synced(L)) return 0;
	const ZoomGates::GateId g = ZoomGates::Gate(luaL_checkstring(L, 1));
	if (g == ZoomGates::NO_GATE) return 0;
	lua_pushboolean(L, ZoomGates::GateOpen(g));
	lua_pushnumber(L, ZoomGates::GateValue(g, 0.0f));
	lua_pushnumber(L, ZoomGates::GateStart(g, 0.0f));
	lua_pushnumber(L, ZoomGates::GateEnd(g, View::NO_END));
	return 4;
}

// The global mask leaves depth rows open. Query the actual particle
// decision for a point in the player view, including the capture override.
int LEffectAt(lua_State* L) {
	if (Synced(L)) return 0;
	const auto g = ZoomGates::Gate(luaL_checkstring(L, 1));
	const auto& table = Shared().view.table;
	if (g < 0 || g >= table.count || table.gates[g].unit != View::RowUnit::Depth) return 0;
	const CCamera* pc = CCameraHandler::GetCamera(CCamera::CAMTYPE_PLAYER);
	if (pc == nullptr) return 0;
	const float3 pos{luaL_checkfloat(L, 2), luaL_checkfloat(L, 3), luaL_checkfloat(L, 4)};
	const float depth = (pos - pc->GetPos()).dot(pc->GetForward());
	const float scale = CCustomExplosionGenerator::cegCullOn ? CCustomExplosionGenerator::CutScale(CCustomExplosionGenerator::cegCullScale, pc) : 0.0f;
	const float cutoff = table.gates[g].to;
	lua_pushboolean(L, View::EffectVisible(depth, cutoff, scale));
	lua_pushnumber(L, depth);
	lua_pushnumber(L, cutoff > 0.0f ? cutoff * scale : 0.0f);
	return 3;
}

int LDetailFactor(lua_State* L) {
	if (Synced(L)) return 0;
	lua_pushnumber(L, ZoomGates::DetailFactor(luaL_checkstring(L, 1)));
	return 1;
}

int LMinimapGap(lua_State* L) {
	if (Synced(L)) return 0;
	lua_pushnumber(L, View::MinimapGapSeconds(Shared().config.minimap, Shared().view.level));
	return 1;
}

int LMinimapLayersOff(lua_State* L) {
	if (Synced(L)) return 0;
	lua_pushboolean(L, ZoomGates::MinimapLayersOff());
	return 1;
}

int LShadowDistance(lua_State* L) {
	if (Synced(L)) return 0;
	const View::ShadowCutConfig& c = Shared().config.shadow_cut;
	const int setting = View::ShadowClamp(c, static_cast<float>(SettingInt(c.setting, c.setting_default)));
	lua_pushinteger(L, setting);
	lua_pushboolean(L, Shared().shadow.far);
	lua_pushnumber(L, View::ShadowCutZoom(c, setting, ViewSet::ModOption("shadow_zoom_cap") != "0"));
	return 3;
}

int LSetShadowDistance(lua_State* L) {
	if (Synced(L)) return 0;
	SetShadowDistance(luaL_checkfloat(L, 1));
	return 0;
}

int LShadowFix(lua_State* L) {
	if (Synced(L)) return 0;
	const uint8_t mask = static_cast<uint8_t>(luaL_checkint(L, 1));
	lua_pushinteger(L, View::ShadowMask(Shared().config.shadow_cut, mask, Shared().shadow.far));
	return 1;
}

int LZoomSwitch(lua_State* L) {
	if (Synced(L)) return 0;
	lua_pushnumber(L, SwitchLevel());
	lua_pushnumber(L, Shared().scene.reflection);
	lua_pushboolean(L, true);
	return 3;
}

int LZoomSwitchLevels(lua_State* L) {
	if (Synced(L)) return 0;
	const auto& levels = Shared().config.zoom_switch.levels;
	lua_createtable(L, 3, 0);
	int i = 0;
	for (const float level : levels) {
		lua_pushnumber(L, level);
		lua_rawseti(L, -2, ++i);
	}
	return 1;
}

int LSetZoomSwitch(lua_State* L) {
	if (Synced(L)) return 0;
	float value = luaL_checkfloat(L, 1);
	if (value > 1) value /= PERCENT;
	const View::ZoomSwitchConfig& z = Shared().config.zoom_switch;
	const float level = View::ZoomSwitchLevel(z, value);
	const bool known = level == value;
	if (known) configHandler->Set(z.setting, static_cast<int>(level * PERCENT + 0.5f));   // DESIGN: fraction to percent
	lua_pushboolean(L, known);
	return 1;
}

int LSetEngineFog(lua_State* L) {
	if (Synced(L)) return 0;
	Shared().engineFog = lua_toboolean(L, 1) != 0;
	return 0;
}

int LReport(lua_State* L) {
	if (Synced(L)) return 0;
	Shared().view.log.Record(luaL_checkstring(L, 1), luaL_checkint(L, 2), luaL_checkfloat(L, 3));
	return 0;
}

// A per-model cutoff gives away the model class, even if the caller only knows a radar blip.
const CUnit* VisibleModel(lua_State* L, int id) {
	const CUnit* u = unitHandler.GetUnit(id);
	if (!u) return nullptr;
	const bool visible = CLuaHandle::GetHandleReadAllyTeam(L) < 0 ? CLuaHandle::GetHandleFullRead(L) : LuaUtils::IsUnitInLos(L, u);
	return visible && !Fakes::Is(u) ? u : nullptr;
}
bool VisibleFeature(lua_State* L, int id) {
	const auto* f = featureHandler.GetFeature(id);
	return f && LuaUtils::IsFeatureVisible(L, f);
}

// PropFade(featureID) -> alpha 0..1, "kind" | "zoom" | "none"; nil: not a prop judged here (RND-004 F/K)
int LPropFade(lua_State* L) {
	if (Synced(L)) return 0;
	const ViewSet::ViewObjects* o = ViewSet::ViewObjects::Current();
	float alpha = 1.0f;
	const char* by = "none";
	const int id = luaL_checkint(L, 1);
	if (!o || !VisibleFeature(L, id) || !o->PropFade(id, alpha, by)) return 0;
	lua_pushnumber(L, alpha);
	lua_pushstring(L, by);
	return 2;
}

int PushLod(lua_State* L, bool feature) {
	if (Synced(L)) return 0;
	const ViewSet::ViewObjects* o = ViewSet::ViewObjects::Current();
	const int id = luaL_checkint(L, 1);
	const CUnit* unit = feature ? nullptr : VisibleModel(L, id);
	if (feature ? !VisibleFeature(L, id) : !unit) return 0;
	const int level = o == nullptr ? -1 : o->LodLevel(feature, id);
	if (level < 0) return 0;
	lua_pushnumber(L, unit && SupComModelCutoff::HideModel(unit) ? 1 : level);
	return 1;
}
// UnitLodLevel(unitID) / FeatureLodLevel(featureID) -> 0 model drawn, 1 removed by its zoom; nil: unknown (RND-003 B/G/H)
int LUnitLodLevel(lua_State* L) { return PushLod(L, false); }
int LFeatureLodLevel(lua_State* L) { return PushLod(L, true); }

// UnitLodMesh(unitID) / FeatureLodMesh(featureID) -> the mesh of the def's LOD chain this view picks, 0 the full one (RND-003 B/G/H)
int LUnitLodMesh(lua_State* L) {
	const CUnit* u = Synced(L) ? nullptr : VisibleModel(L, luaL_checkint(L, 1));
	if (u == nullptr) return 0;
	lua_pushinteger(L, SupComModelCutoff::LodMesh(u));
	return 1;
}
int LFeatureLodMesh(lua_State* L) {
	const int id = luaL_checkint(L, 1);
	if (Synced(L) || !VisibleFeature(L, id)) return 0;
	lua_pushinteger(L, SupComModelCutoff::LodMesh(featureHandler.GetFeature(id)));
	return 1;
}

// UnitDissolve(unitID) -> alpha 0..1 for the model shader's dissolve fade near the model cutoff; nil: no such unit (20-037)
int LUnitDissolve(lua_State* L) {
	if (Synced(L)) return 0;
	const CUnit* u = VisibleModel(L, luaL_checkint(L, 1));
	if (u == nullptr) return 0;
	lua_pushnumber(L, SupComModelCutoff::DissolveAlpha(u));
	return 1;
}

} // namespace

void SetShadowDistance(float value) {
	const View::ShadowCutConfig& c = Shared().config.shadow_cut;
	configHandler->Set(c.setting, View::ShadowClamp(c, value));
}

void PushZoomBridge(lua_State* L) {
	const std::pair<const char*, lua_CFunction> calls[] = {
		{"Level", LLevel}, {"WholeMap", LWholeMap}, {"Bounds", LBounds}, {"Changes", LChanges}, {"Gate", LGate}, {"EffectAt", LEffectAt},
		{"DetailFactor", LDetailFactor}, {"MinimapGap", LMinimapGap}, {"MinimapLayersOff", LMinimapLayersOff},
		{"ShadowDistance", LShadowDistance}, {"SetShadowDistance", LSetShadowDistance}, {"ShadowFix", LShadowFix},
		{"ZoomSwitch", LZoomSwitch}, {"ZoomSwitchLevels", LZoomSwitchLevels}, {"SetZoomSwitch", LSetZoomSwitch},
		{"SetEngineFog", LSetEngineFog}, {"Report", LReport},
		{"PropFade", LPropFade}, {"UnitLodLevel", LUnitLodLevel}, {"FeatureLodLevel", LFeatureLodLevel},
		{"UnitLodMesh", LUnitLodMesh}, {"FeatureLodMesh", LFeatureLodMesh}, {"UnitDissolve", LUnitDissolve},
	};
	for (const auto& [name, fn] : calls) LuaPushRawNamedCFunc(L, name, fn);
}

} // namespace KT1
