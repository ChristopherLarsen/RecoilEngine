/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Spring.KT1.HudHost (HudHostBridge.h).

#include "HudHostBridge.h"
#include "HudDocument.h"
#include "HudHostShared.h"
#include "HudStatusPanel.h"

#include "Game/KT1/Core/HudHost/PanelGeometry.h"
#include "Game/KT1/Core/HudHost/PanelVisibility.h"
#include "Game/KT1/Host/HudDriver.h"
#include "Game/KT1/KT1Registry.h"

#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "lib/lua/include/LuaInclude.h"
#include "lib/lua/include/LuaUser.h"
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
	in.uiscale = static_cast<float>(luaL_optnumber(L, 1, 0));
	in.displayScale = static_cast<float>(luaL_optnumber(L, 2, 0));
	in.ecoDp = lua_isnumber(L, 3) ? static_cast<float>(lua_tonumber(L, 3)) : -1.0f;
	in.layoutC = lua_isnoneornil(L, 4) ? true : lua_toboolean(L, 4) != 0;
	const float eff = H::EffectiveScale(s.rules, in);
	s.lastDpRatio = (in.vsy / 1080.0f) * eff;   // DESIGN: HUD UI scale baseline, hud_core.lua
	bool applied = false;
	const Rule* rule = Registry::Get().Find("HudHost");
	if (rule != nullptr && rule->Enabled() && rule->SwitchMode() == Rule::Mode::On) {
		if (Rml::Context* context = RmlGui::GetContext("hud")) {
			context->SetDensityIndependentPixelRatio(s.lastDpRatio);
			applied = true;
		}
	}
	lua_pushnumber(L, s.lastDpRatio);
	lua_pushnumber(L, eff);
	lua_pushboolean(L, applied);
	return 3;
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
	lua_pushnumber(L, H::ClampUiScale(static_cast<float>(luaL_checknumber(L, 1))));
	return 1;
}

int LUpdateStatus(lua_State* L) {
	if (Synced(L)) return 0;
	const auto text = UpdateHudStatus(lua_toboolean(L, 1), lua_toboolean(L, 2));
	if (!text) return 0;
	lua_pushlstring(L, text->data(), text->size());
	return 1;
}

int LClearStatus(lua_State* L) {
	if (!Synced(L)) ClearHudStatus();
	return 0;
}

bool HudUiCaller(lua_State* L) {
	auto* ui = RmlGui::GetLuaState();
	return ui != nullptr && CLuaHandle::GetHandle(L) == CLuaHandle::GetHandle(ui);
}

Rml::ElementDocument* PanelDocument(lua_State* L) {
	if (!HudUiCaller(L)) return nullptr;
	const Rule* rule = Registry::Get().Find("HudHost");
	if (rule == nullptr || !rule->Enabled() || rule->SwitchMode() != Rule::Mode::On) return nullptr;
	return OwnedHudDocument();
}

constexpr const char* VISIBILITY_OWNER = "data-kt1-hud-visibility";
std::optional<H::PanelVisibility> visibility;

Rml::String ReadString(lua_State* L, int index) {
	size_t length = 0;
	const char* data = lua_tolstring(L, index, &length);
	return Rml::String(data, length);
}

void SetPanelClass(Rml::ElementDocument& document, const Rml::String& id, const char* name, bool on) {
	if (auto* element = document.GetElementById(id)) element->SetClass(name, on);
}

int LTakeVisibility(lua_State* L) {
	auto* document = PanelDocument(L);
	if (document == nullptr || !lua_istable(L, 1) || visibility) return 0;
	auto& state = visibility.emplace(lua_toboolean(L, 2));
	lua_pushnil(L);
	while (lua_next(L, 1) != 0) {
		if (lua_type(L, -2) == LUA_TSTRING) state.SetWanted(ReadString(L, -2), lua_toboolean(L, -1));
		lua_pop(L, 1);
	}
	document->SetAttribute(VISIBILITY_OWNER, true);
	lua_pushboolean(L, true);
	return 1;
}

int LReleaseVisibility(lua_State* L) {
	// Lua must be able to take back the wishes after the switch was disabled.
	if (!HudUiCaller(L) || !visibility) return 0;
	lua_createtable(L, 0, static_cast<int>(visibility->Wants().size()));
	for (const auto& [id, on] : visibility->Wants()) {
		lua_pushlstring(L, id.data(), id.size());
		lua_pushboolean(L, on);
		lua_rawset(L, -3);
	}
	ResetHudPanelVisibility();
	return 1;
}

int LShowPanel(lua_State* L) {
	auto* document = PanelDocument(L);
	if (document == nullptr || !visibility || lua_type(L, 1) != LUA_TSTRING) return 0;
	const auto id = ReadString(L, 1);
	SetPanelClass(*document, id, "hidden", visibility->SetWanted(id, lua_toboolean(L, 2)));
	lua_pushboolean(L, true);
	return 1;
}

int LPanelWanted(lua_State* L) {
	if (PanelDocument(L) == nullptr || !visibility || lua_type(L, 1) != LUA_TSTRING) return 0;
	lua_pushboolean(L, visibility->Visible(ReadString(L, 1)));
	return 1;
}

int LSetVisibility(lua_State* L) {
	auto* document = PanelDocument(L);
	if (document == nullptr || !visibility) return 0;
	std::optional<bool> hideAll;
	if (!lua_isnoneornil(L, 2)) hideAll = lua_toboolean(L, 2) != 0;
	visibility->SetHidden(lua_toboolean(L, 1), hideAll, [&](const Rml::String& id, const char* name, bool on) {
		SetPanelClass(*document, id, name, on);
	});
	lua_pushboolean(L, true);
	return 1;
}

std::optional<H::PanelRect> ReadPanelRect(Rml::ElementDocument& document, const Rml::String& id, float viewHeight) {
	Rml::Element* element = document.GetElementById(id);
	if (element == nullptr) return std::nullopt;
	for (const Rml::Element* parent = element; parent != nullptr; parent = parent->GetParentNode()) {
		if (parent->IsClassSet("hidden") || parent->IsClassSet("collapsed")) return std::nullopt;
	}
	const float width = element->GetOffsetWidth();
	const float height = element->GetOffsetHeight();
	if (width <= 0.0f || height <= 0.0f) return std::nullopt;
	const float left = element->GetAbsoluteLeft();
	const float top = element->GetAbsoluteTop();
	return H::VisiblePanelRect(left, top, width, height, viewHeight);
}

int LPanelRect(lua_State* L) {
	auto* document = PanelDocument(L);
	if (document == nullptr || lua_type(L, 1) != LUA_TSTRING) return 0;
	size_t length = 0;
	const char* id = lua_tolstring(L, 1, &length);
	const auto rect = ReadPanelRect(*document, Rml::String(id, length), globalRendering->viewSizeY);
	lua_pushboolean(L, true);
	if (!rect) return 1;
	lua_pushnumber(L, rect->x);
	lua_pushnumber(L, rect->y);
	lua_pushnumber(L, rect->width);
	lua_pushnumber(L, rect->height);
	return 5;
}

int LPanelClearance(lua_State* L) {
	auto* document = PanelDocument(L);
	if (document == nullptr) return 0;
	const float width = globalRendering->viewSizeX;
	const float height = globalRendering->viewSizeY;
	const auto clear = H::CollectPanelClearance(
		[&](const char* id) { return ReadPanelRect(*document, id, height); },
		[](float value, char* buffer) { spring_lua_format(value, "%.0f", buffer); },
		width, height);
	lua_createtable(L, static_cast<int>(clear.count), 0);
	for (size_t i = 0; i < clear.count; ++i) {
		const auto& bounds = clear.bounds[i];
		lua_createtable(L, static_cast<int>(bounds.size()), 0);
		for (size_t axis = 0; axis < bounds.size(); ++axis) {
			lua_pushnumber(L, bounds[axis]);
			lua_rawseti(L, -2, static_cast<int>(axis + 1));
		}
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	lua_pushlstring(L, clear.signature.data(), clear.signature.size());
	return 2;
}

int LStartLayout(lua_State* L) {
	if (!HudUiCaller(L) || !lua_istable(L, 1)) return 0;

	lua_getfield(L, 1, "layout");
	std::optional<std::string_view> saved;
	if (lua_type(L, -1) == LUA_TSTRING) {
		size_t length = 0;
		const char* value = lua_tolstring(L, -1, &length);
		saved = std::string_view(value, length);
	} else if (!lua_isnil(L, -1)) {
		// Lua compares every non-string value unequal to the layout name.
		saved = std::string_view{};
	}
	std::string layout;
	int stamp = 0;
	const auto start = H::StartLayout(saved, layout, stamp);
	lua_pop(L, 1);
	lua_pushinteger(L, stamp);
	lua_setfield(L, 1, "layoutC");
	lua_pushlstring(L, layout.data(), layout.size());
	lua_setfield(L, 1, "layout");
	lua_pushlstring(L, start.layout.data(), start.layout.size());
	lua_pushboolean(L, start.migrated);
	return 2;
}

int LOpenDocument(lua_State* L) {
	lua_pushboolean(L, HudUiCaller(L) && lua_istable(L, 1) && OpenHudDocument(L, 1));
	return 1;
}

int LCloseDocument(lua_State* L) {
	if (HudUiCaller(L)) CloseHudDocument();
	return 0;
}

} // namespace

void ResetHudPanelVisibility() {
	if (visibility) {
		if (auto* document = OwnedHudDocument()) document->RemoveAttribute(VISIBILITY_OWNER);
		visibility.reset();
	}
}

void PushHudHostBridge(lua_State* L) {
	LuaPushNamedCFunc(L, "Apply", LApply);
	LuaPushNamedCFunc(L, "Report", LReport);
	LuaPushNamedCFunc(L, "ClampScale", LClampScale);
	LuaPushNamedCFunc(L, "UpdateStatus", LUpdateStatus);
	LuaPushNamedCFunc(L, "ClearStatus", LClearStatus);
	LuaPushNamedCFunc(L, "TakeVisibility", LTakeVisibility);
	LuaPushNamedCFunc(L, "ReleaseVisibility", LReleaseVisibility);
	LuaPushNamedCFunc(L, "ShowPanel", LShowPanel);
	LuaPushNamedCFunc(L, "PanelWanted", LPanelWanted);
	LuaPushNamedCFunc(L, "SetVisibility", LSetVisibility);
	LuaPushNamedCFunc(L, "PanelRect", LPanelRect);
	LuaPushNamedCFunc(L, "PanelClearance", LPanelClearance);
	LuaPushNamedCFunc(L, "StartLayout", LStartLayout);
	LuaPushNamedCFunc(L, "OpenDocument", LOpenDocument);
	LuaPushNamedCFunc(L, "CloseDocument", LCloseDocument);
	LuaPushNamedCFunc(L, "Widgets", HudDriver::LWidgets);
	LuaPushNamedCFunc(L, "Bind", HudDriver::LBind);
}

} // namespace KT1
