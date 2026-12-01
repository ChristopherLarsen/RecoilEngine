/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U04: native converter readout at the original widget's Update and unit call-ins.

#include "Game/KT1/Host/HudConverterReads.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/UI/HudHost/HudDocument.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Rml/Backends/RmlUi_Backend.h"
#include "lib/lua/include/LuaInclude.h"
#include "lib/lua/include/LuaUser.h"

#include <RmlUi/Core.h>
#include <cmath>
#include <string>

namespace KT1 {
namespace {

namespace Panel = Core::HudConverter;
constexpr char NAME[] = "HudConverter";
constexpr char OWNER[] = "data-kt1-hud-converter";

Panel::Tracker tracker;
Rml::ObserverPtr<Rml::Element> ownedPanel;
std::string lastMarkup;

bool InHud(lua_State* L) {
	if (CLuaHandle::GetHandleSynced(L)) return false;
	auto* ui = RmlGui::GetLuaState();
	return ui != nullptr && CLuaHandle::GetHandle(L) == CLuaHandle::GetHandle(ui);
}

void Reset() {
	if (auto* panel = ownedPanel.get()) panel->RemoveAttribute(OWNER);
	ownedPanel.reset();
	lastMarkup.clear();
	tracker = {};
}

int LReset(lua_State* L) {
	if (InHud(L)) Reset();
	return 0;
}

std::string Format(float value) {
	// DESIGN: hud_converter.lua uses whole numbers from 100 and one decimal below it.
	if (value >= 100.0f) return std::to_string(static_cast<LUA_INTFRM_T>(std::floor(value + 0.5f)));
	char buffer[64];
	spring_lua_format(value, "%.1f", buffer);
	return buffer;
}

std::string Markup(const Panel::Readout& out) {
	return "<div class=\"panel-title\">Converters</div><div class=\"cv-row\">" + std::to_string(out.active)
		+ " active, " + std::to_string(out.inactive) + " off</div>"
		+ "<div class=\"cv-row ic-r2\">Power to run all " + Format(out.need) + "/s, using " + Format(out.used)
		+ "/s</div><div class=\"cv-row ic-r1\">Material made " + Format(out.made) + "/s</div>";
}

int LTrack(lua_State* L) {
	if (!InHud(L)) return 0;
	TrackHudConverter(tracker, luaL_checkinteger(L, 1), luaL_checkinteger(L, 2), luaL_checkinteger(L, 3));
	return 0;
}

int LTaken(lua_State* L) {
	if (InHud(L)) tracker.Taken(luaL_checkinteger(L, 1), luaL_checkinteger(L, 2));
	return 0;
}

int LForget(lua_State* L) {
	if (InHud(L)) tracker.Forget(luaL_checkinteger(L, 1));
	return 0;
}

int LRefresh(lua_State* L) {
	if (!InHud(L)) return 0;
	const auto* rule = Registry::Get().Find(NAME);
	if (rule == nullptr || !rule->Enabled() || rule->SwitchMode() != Rule::Mode::On) return 0;
	auto* document = OwnedHudDocument();
	auto* panel = document == nullptr ? nullptr : document->GetElementById("converter");
	if (panel == nullptr) return 0;
	if (panel != ownedPanel.get()) {
		Reset();
		ownedPanel = panel->GetObserverPtr();
	}

	const auto view = ReadHudConverters(L, tracker);
	if (!view) return 0;
	const auto& out = view->counts;
	if (out.Any()) {
		const auto markup = Markup(out);
		if (markup != lastMarkup) {
			panel->SetInnerRML(markup);
			lastMarkup = markup;
		}
	}
	if (!panel->HasAttribute(OWNER)) panel->SetAttribute(OWNER, true);

	lua_createtable(L, 0, 5);
	LuaPushNamedNumber(L, "active", out.active);
	LuaPushNamedNumber(L, "inactive", out.inactive);
	LuaPushNamedNumber(L, "need", out.need);
	LuaPushNamedNumber(L, "used", out.used);
	LuaPushNamedNumber(L, "made", out.made);
	lua_pushboolean(L, out.Visible(lua_toboolean(L, 1), view->spectating));
	return 2;
}

class HudConverter : public Rule {
public:
	HudConverter() : Rule(Info()) {}
	static RuleInfo Info() {
		RuleInfo info{NAME, 1, false, "LuaUI/Widgets/hud_converter.lua (converter readout)", false};
		info.persist = Core::Registry::Persist::Stateless; // UI-only cache, rebuilt from loaded units.
		return info;
	}

	void PushLua(lua_State* L) override {
		LuaPushNamedCFunc(L, "Reset", LReset);
		LuaPushNamedCFunc(L, "Track", LTrack);
		LuaPushNamedCFunc(L, "Taken", LTaken);
		LuaPushNamedCFunc(L, "Forget", LForget);
		LuaPushNamedCFunc(L, "Refresh", LRefresh);
	}
};

} // namespace

KT1_REGISTER_SYSTEM(HudConverter, 8020, HudConverter)

} // namespace KT1
