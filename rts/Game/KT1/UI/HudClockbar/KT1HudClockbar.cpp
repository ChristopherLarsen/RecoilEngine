/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U02: top clock and speed presentation at the existing hud_score Lua call-in.

#include "Game/KT1/Host/HudClockbarReads.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/UI/HudHost/HudDocument.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Rml/Backends/RmlUi_Backend.h"
#include "lib/lua/include/LuaInclude.h"
#include "lib/lua/include/LuaUser.h"

#include <RmlUi/Core.h>
#include <cstdio>
#include <string>

namespace KT1 {
namespace {

constexpr char NAME[] = "HudClockbar";
constexpr char OWNER[] = "data-kt1-hud-clockbar";

Rml::ObserverPtr<Rml::Element> ownedBar;

bool InHud(lua_State* L) {
	if (CLuaHandle::GetHandleSynced(L)) return false;
	auto* ui = RmlGui::GetLuaState();
	return ui != nullptr && CLuaHandle::GetHandle(L) == CLuaHandle::GetHandle(ui);
}

void Release() {
	if (auto* bar = ownedBar.get()) bar->RemoveAttribute(OWNER);
	ownedBar.reset();
}

int LRelease(lua_State* L) {
	if (InHud(L)) Release();
	return 0;
}

void Text(Rml::Element& element, const char* text) {
	if (element.GetInnerRML() != text) element.SetInnerRML(text);
}

int LRefresh(lua_State* L) {
	if (!InHud(L)) return 0;
	const auto* rule = Registry::Get().Find(NAME);
	if (rule == nullptr || !rule->Enabled() || rule->SwitchMode() != Rule::Mode::On) return 0;

	auto* document = OwnedHudDocument();
	auto* bar = document == nullptr ? nullptr : document->GetElementById("clockbar");
	if (bar == nullptr) return 0;
	auto* clock = bar->GetElementById("cb-clock");
	auto* speed = bar->GetElementById("cb-speed");
	auto* pause = bar->GetElementById("cb-pause");
	auto* slower = bar->GetElementById("cb-slower");
	auto* faster = bar->GetElementById("cb-faster");
	if (!clock || !speed || !pause || !slower || !faster) return 0;
	const auto input = ReadHudClockbar(L, lua_toboolean(L, 1));
	if (!input) return 0;
	const auto out = Core::HudClockbar::Project(*input);

	char time[32];
	char rate[64];
	std::snprintf(time, sizeof(time), "%02d:%02d", out.minutes, out.seconds);
	spring_lua_format(out.speed, "%.1f", rate);
	const std::string speedText = std::string(rate) + "x";
	Text(*clock, time);
	Text(*speed, speedText.c_str());
	speed->SetClass("lag", out.lag);
	bar->SetClass("fixed", out.fixed);
	slower->SetClass("off", out.fixed);
	faster->SetClass("off", out.fixed);
	bar->SetClass("paused", out.paused);
	pause->SetClass("on", out.paused);
	if (auto* body = document->GetElementById("hud")) body->SetClass("is-paused", out.paused);
	if (ownedBar.get() != bar) {
		Release();
		ownedBar = bar->GetObserverPtr();
	}
	if (!bar->HasAttribute(OWNER)) bar->SetAttribute(OWNER, true);
	lua_pushboolean(L, true);
	return 1;
}

class HudClockbar : public Rule {
public:
	HudClockbar() : Rule(Info()) {}
	static RuleInfo Info() {
		RuleInfo info{NAME, 1, false, "LuaUI/Widgets/hud_score.lua (top clockbar readout)", false};
		info.persist = Core::Registry::Persist::Stateless;
		return info;
	}

	void PushLua(lua_State* L) override {
		LuaPushNamedCFunc(L, "Refresh", LRefresh);
		LuaPushNamedCFunc(L, "Release", LRelease);
	}
};

} // namespace

KT1_REGISTER_SYSTEM(HudClockbar, 8003, HudClockbar)

} // namespace KT1
