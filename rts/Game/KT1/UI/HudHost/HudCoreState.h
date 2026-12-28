/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface: the HUD core's state in one LuaUI and its reads of WG.hud (HudStore.cpp).

#ifndef KT1_UI_HUD_CORE_STATE_H
#define KT1_UI_HUD_CORE_STATE_H

#include "Game/KT1/Core/HudHost/HudHostRules.h"
#include "Game/KT1/Core/HudHost/PanelGeometry.h"
#include "Game/KT1/Core/HudHost/PanelVisibility.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "lib/lua/include/LuaInclude.h"
#include "lib/lua/include/LuaUser.h"

#include <array>

namespace KT1::HudCore {

struct State {
	int wg = LUA_NOREF, spring = LUA_NOREF, hud = LUA_NOREF, modalClose = LUA_NOREF, clear = LUA_NOREF;   // in the Lua registry
	Core::HudHost::ScaleRules rules;
	Core::HudHost::PanelVisibility visibility;
	std::string modal, clearSignature, status;
	std::vector<int> selection, sorted;
	float iconSwitch = -1.0f, iconAt = 0.0f, ecoAt = 0.0f, statusAt = 0.0f, clearAt = 0.0f, displayScale = 0.0f;
	bool keep = false, displayRead = false, statusShown = false;
};
inline std::unique_ptr<State> state;     // of the running LuaUI: made by HudStore.cpp before any function that reads it

inline void Ref(lua_State* L, int ref) { lua_rawgeti(L, LUA_REGISTRYINDEX, ref); }
void PushWg(lua_State* L, std::initializer_list<const char*> path);   // nil when a step is missing
bool Flag(lua_State* L, const char* field);                            // of hud
void SetFlag(lua_State* L, const char* field, bool on);
float Number(lua_State* L, const char* field, float def);
void SetNumber(lua_State* L, const char* field, float value);
HudKit::Value ProfileValue(lua_State* L, const char* key);
bool ProfileFlag(lua_State* L, const char* key);                       // Lua's truth
void SetProfile(lua_State* L, const char* key, const HudKit::Value& value);
void Emit(lua_State* L, const char* event, int count);                 // the count values on the top are the arguments; they are taken
void PushSelection(lua_State* L);                                      // Spring.GetSelectedUnits, as the widgets have it
void ShowPart(const std::string& id, bool on);                         // hud.show
float DisplayScale(lua_State* L);                                      // Q10: of a windowed display; 0: not reported
Core::HudHost::ScaleInputs ScaleInputs(lua_State* L);
void ApplyScale(lua_State* L);
void SaveProfile(lua_State* L);
void SetHidden(lua_State* L, bool on, std::optional<bool> hideAll);
void SetHideAll(lua_State* L, bool on);
void UpdateMinimap(lua_State* L, const std::array<int, 4>* pending = nullptr);
void Status(lua_State* L);
int PushTable(lua_State* L, std::initializer_list<std::pair<const char*, lua_CFunction>> list);   // its place on the stack
void PushWidget(lua_State* L);

} // namespace KT1::HudCore

#endif
