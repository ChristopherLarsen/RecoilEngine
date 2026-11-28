/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 GroundShade: Spring.KT1.GroundShade, unsynced Lua only (LUA-FREE D08). Beside the calls GroundShadeBridge.h
// lists, what the widget that hosts the draw needs:
//   CanDraw()      -> bool   false: the fxevents system is not on or publishes no def table; the widget draws itself
//   SetHosted(on)            the widget calls Draw in its DrawWorldPreUnit; the system's own phase then draws nothing
//   SetLimited(on)           the frame rate guard (WG.fx.Limiting) holds level 1
//   Draw(now)      -> drawn, painted   in a draw call-in, at the widget's clock (os.clock seconds)
//   Paint(now)               the textures only (capture mode: kept in step while the widget draws its own picture)

#include "Game/KT1/Draw/GroundShade/GroundShadeBridge.h"

#include <algorithm>
#include <cmath>

#include "Game/KT1/Draw/GroundShade/GroundShadeSystem.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaOpenGL.h"
#include "Lua/LuaUtils.h"
#include "System/TimeProfiler.h"

namespace KT1::GroundShade {
namespace {

float Number(lua_State* L, int i) { return static_cast<float>(luaL_checknumber(L, i)); }

// math.floor(tonumber(n) or 0), held to 0 .. 2
int LSetLevel(lua_State* L) {
	if (System* s = System::Running()) {
		const float asked = std::floor(static_cast<float>(lua_tonumber(L, 1)));
		s->SetLevel(ClampLevel(asked));
	}
	return 0;
}

int LGetLevel(lua_State* L) {
	System* s = System::Running();
	lua_pushnumber(L, s != nullptr ? s->Level() : 0);
	return 1;
}

int LGetEffective(lua_State* L) {
	System* s = System::Running();
	lua_pushnumber(L, s != nullptr ? s->Effective() : 0);
	return 1;
}

int LBlobs(lua_State* L) {
	System* s = System::Running();
	lua_pushnumber(L, s != nullptr ? s->BlobCount() : 0);
	return 1;
}

int LAddBlob(lua_State* L) {
	if (System* s = System::Running()) {
		const float strength = static_cast<float>(luaL_optnumber(L, 4, s->DefaultStrength()));   // DESIGN: argument 4
		s->Add(Number(L, 1), Number(L, 2), Number(L, 3), strength);   // DESIGN: x, z, radius
	}
	return 0;
}

int LCostMs(lua_State* L) {
	const System* s = System::Running();
	lua_pushnumber(L, s != nullptr ? s->CostMs() : 0.0f);
	return 1;
}

int LResetCost(lua_State*) {
	if (System* s = System::Running()) s->ResetCost();
	return 0;
}

int LCanDraw(lua_State* L) {
	const System* s = System::Running();
	lua_pushboolean(L, s != nullptr && s->CanDraw());
	return 1;
}

int LSetHosted(lua_State* L) {
	if (System* s = System::Running()) s->SetHosted(lua_toboolean(L, 1));
	return 0;
}

int LSetLimited(lua_State* L) {
	if (System* s = System::Running()) s->SetLimited(lua_toboolean(L, 1));
	return 0;
}

int LDraw(lua_State* L) {
	System::FrameResult result;
	System* s = System::Running();
	if (s != nullptr && s->Hosted() && LuaOpenGL::IsDrawingEnabled(L)) {
		SCOPED_TIMER("KT1::GroundShade");
		result = s->Frame(Number(L, 1), true);
	}
	lua_pushboolean(L, result.drawn);
	lua_pushboolean(L, result.painted);
	return 2;   // DESIGN: drawn, painted
}

int LPaint(lua_State* L) {
	System* s = System::Running();
	if (s != nullptr && LuaOpenGL::IsDrawingEnabled(L)) {
		SCOPED_TIMER("KT1::GroundShade");
		s->Frame(Number(L, 1), false);
	}
	return 0;
}

} // namespace

void PushGroundShadeBridge(lua_State* L) {
	if (CLuaHandle::GetHandleSynced(L)) return;
	LuaPushRawNamedCFunc(L, "SetLevel", LSetLevel);
	LuaPushRawNamedCFunc(L, "GetLevel", LGetLevel);
	LuaPushRawNamedCFunc(L, "GetEffective", LGetEffective);
	LuaPushRawNamedCFunc(L, "Blobs", LBlobs);
	LuaPushRawNamedCFunc(L, "AddBlob", LAddBlob);
	LuaPushRawNamedCFunc(L, "CostMs", LCostMs);
	LuaPushRawNamedCFunc(L, "ResetCost", LResetCost);
	LuaPushRawNamedCFunc(L, "CanDraw", LCanDraw);
	LuaPushRawNamedCFunc(L, "SetHosted", LSetHosted);
	LuaPushRawNamedCFunc(L, "SetLimited", LSetLimited);
	LuaPushRawNamedCFunc(L, "Draw", LDraw);
	LuaPushRawNamedCFunc(L, "Paint", LPaint);
}

} // namespace KT1::GroundShade
