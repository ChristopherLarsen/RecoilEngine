/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Spring.KT1.HudHost (HudHostBridge.h).

#include "HudHostBridge.h"
#include "HudHostShared.h"

#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "lib/lua/include/LuaInclude.h"
#include "Rendering/GlobalRendering.h"
#include "Rml/Backends/RmlUi_Backend.h"

#include <RmlUi/Core.h>
#include <cmath>

namespace KT1 {
namespace {

namespace H = Core::HudHost;

constexpr float SAME = 1e-4f;   // DESIGN: dp ratios this close are the same (float noise between Lua and C++)

bool Synced(lua_State* L) { return CLuaHandle::GetHandleSynced(L); }

int LApply(lua_State* L) {
	if (Synced(L)) return 0;
	HudHostShared& s = HudShared();
	H::ScaleInputs in;
	in.vsx = static_cast<float>(globalRendering->viewSizeX);
	in.vsy = static_cast<float>(globalRendering->viewSizeY);
	if (in.vsy <= 0) return 0;
	in.uiscale = static_cast<int>(luaL_optnumber(L, 1, 0));
	in.displayScale = static_cast<float>(luaL_optnumber(L, 2, 0));
	in.ecoDp = lua_isnumber(L, 3) ? static_cast<float>(lua_tonumber(L, 3)) : -1.0f;
	in.layoutC = lua_isnoneornil(L, 4) ? true : lua_toboolean(L, 4) != 0;
	const float eff = H::EffectiveScale(s.rules, in);
	s.lastDpRatio = (in.vsy / 1080.0f) * eff;
	if (s.mode == Mode::On) {
		if (Rml::Context* c = RmlGui::GetContext("hud")) c->SetDensityIndependentPixelRatio(s.lastDpRatio);
	}
	lua_pushnumber(L, s.lastDpRatio);
	lua_pushnumber(L, eff);
	return 2;
}

int LReport(lua_State* L) {
	if (Synced(L)) return 0;
	HudHostShared& s = HudShared();
	if (s.mode != Mode::Check) return 0;
	++s.compared;
	if (std::fabs(static_cast<float>(luaL_checknumber(L, 1)) - s.lastDpRatio) > SAME) ++s.differed;
	return 0;
}

int LClampScale(lua_State* L) {
	if (Synced(L)) return 0;
	lua_pushinteger(L, H::ClampUiScale(static_cast<int>(luaL_checknumber(L, 1))));
	return 1;
}

} // namespace

void PushHudHostBridge(lua_State* L) {
	LuaPushNamedCFunc(L, "Apply", LApply);
	LuaPushNamedCFunc(L, "Report", LReport);
	LuaPushNamedCFunc(L, "ClampScale", LClampScale);
}

} // namespace KT1
