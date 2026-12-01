/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U05: selection condition and activity on the ordinary HUD's unit card.

#include "Game/KT1/Host/HudUnitPanelReads.h"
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
#include <iterator>

namespace KT1 {
namespace {

namespace Panel = Core::HudUnitPanel;
constexpr char NAME[] = "HudUnitPanel";
constexpr char OWNER[] = "data-kt1-hud-unit-panel";
constexpr char DOT[] = " \xC2\xB7 ";
constexpr const char* BAND_NAMES[] = {"hp", "sh", "job"};

Rml::ElementDocument* Document(lua_State* L) {
	if (CLuaHandle::GetHandleSynced(L)) return nullptr;
	auto* ui = RmlGui::GetLuaState();
	if (ui == nullptr || CLuaHandle::GetHandle(L) != CLuaHandle::GetHandle(ui)) return nullptr;
	return OwnedHudDocument();
}

std::string Escape(std::string_view text) {
	std::string out;
	for (const char c: text) {
		switch (c) {
			case '&': out += "&amp;"; break;
			case '<': out += "&lt;"; break;
			case '>': out += "&gt;"; break;
			default: out += c; break;
		}
	}
	return out;
}

std::string Short(float value) {
	// DESIGN (hud_unitpanel.lua): condition numbers shorten to K at five digits.
	if (value >= 10000.0f) {
		char buffer[64];
		spring_lua_format(value / 1000.0f, "%.1f", buffer); // DESIGN: K suffix in hud_unitpanel.lua
		return std::string(buffer) + "K";
	}
	return std::to_string(static_cast<int>(std::floor(value + 0.5f))); // DESIGN: whole-unit rounding in hud_unitpanel.lua
}

void Text(Rml::Element& element, const std::string& text) {
	if (element.GetInnerRML() != text) element.SetInnerRML(text);
}

void PaintBand(Rml::Element& band, int lit, int segments) {
	band.SetClass("hidden", lit < 0);
	if (lit < 0) return;
	for (int i = 0; i < segments; ++i)
		band.GetChild(i)->SetClass("f", i < lit);
}

int Release(lua_State* L) {
	if (auto* doc = Document(L)) {
		if (auto* card = doc->GetElementById("ucard")) card->RemoveAttribute(OWNER);
	}
	return 0;
}

int Refresh(lua_State* L) {
	auto* doc = Document(L);
	if (doc == nullptr) return 0;
	auto* card = doc->GetElementById("ucard");
	if (card == nullptr) return 0;

	const auto decline = [&] {
		card->RemoveAttribute(OWNER);
		return 0;
	};
	const auto* rule = Registry::Get().Find(NAME);
	if (rule == nullptr || !rule->Enabled() || rule->SwitchMode() != Rule::Mode::On) return decline();
	if (lua_type(L, 1) != LUA_TNUMBER || lua_type(L, 2) != LUA_TNUMBER) return decline();
	const int segments = lua_tointeger(L, 2);
	if (segments <= 0) return decline();

	const auto facts = ReadHudUnitPanel(L, lua_tointeger(L, 1));
	if (!facts) return decline();
	const bool multi = facts->selection.count > 1;
	auto* numbers = card->GetElementById("uc-nums");
	auto* state = card->GetElementById("uc-state");
	auto* count = multi ? card->GetElementById("uc-cnt") : nullptr;
	auto* bands = doc->GetElementById("bands");
	if (numbers == nullptr || state == nullptr || (multi && count == nullptr) || bands == nullptr) return decline();

	std::array<Rml::Element*, std::size(BAND_NAMES)> rows{};
	for (size_t i = 0; i < rows.size(); ++i) {
		rows[i] = bands->GetElementById(std::string("band-") + BAND_NAMES[i]);
		if (rows[i] == nullptr || rows[i]->GetNumChildren() != segments) return decline();
	}

	const auto condition = Panel::Read(facts->selection, facts->activity, segments);
	std::string numeral = std::string(DOT) + "HP " + Short(facts->selection.hp) + "/" + Short(facts->selection.maxHp);
	if (condition.lit[1] >= 0) numeral += std::string(DOT) + "SH " + Short(facts->selection.shield);
	if (condition.jobPercent) numeral += std::string(DOT) + "JOB " + std::to_string(*condition.jobPercent) + "%";
	Text(*numbers, numeral);
	Text(*state, Escape(condition.state));
	if (count != nullptr) Text(*count, "x" + std::to_string(facts->selection.count));

	for (size_t i = 0; i < rows.size(); ++i) PaintBand(*rows[i], condition.lit[i], segments);
	rows[0]->SetClass("bad", condition.critical);
	if (condition.lit[1] >= 0)
		rows[1]->SetProperty("opacity", condition.dimShield ? "0.4" : "1"); // DESIGN (2026-10-30 shields review)
	if (!card->HasAttribute(OWNER)) card->SetAttribute(OWNER, true);

	// Preserve the public Lua band's nil-for-hidden and count-for-visible distinction.
	lua_createtable(L, 0, rows.size());
	for (size_t i = 0; i < rows.size(); ++i) {
		if (condition.lit[i] < 0) continue;
		lua_pushinteger(L, condition.lit[i]);
		lua_setfield(L, -2, BAND_NAMES[i]);
	}
	if (multi) return 1;

	lua_createtable(L, 0, 3);
	lua_pushnumber(L, facts->buildSpeed);
	lua_setfield(L, -2, "buildSpeed");
	lua_pushnumber(L, facts->reclaimSpeed);
	lua_setfield(L, -2, "reclaimSpeed");
	if (facts->order) {
		lua_createtable(L, 0, 2);
		lua_pushinteger(L, facts->order->id);
		lua_setfield(L, -2, "id");
		lua_pushboolean(L, facts->order->assist);
		lua_setfield(L, -2, "assist");
		lua_setfield(L, -2, "order");
	}
	if (facts->orderUsesLua) {
		lua_pushboolean(L, true);
		lua_setfield(L, -2, "orderUsesLua");
	}
	return 2;
}

class HudUnitPanel: public Rule {
public:
	HudUnitPanel(): Rule(Info()) {}
	static RuleInfo Info() {
		RuleInfo info{NAME, 1, false, "LuaUI/Widgets/hud_unitpanel.lua (selection condition and activity)", false};
		info.persist = Core::Registry::Persist::Stateless;
		return info;
	}

	void PushLua(lua_State* L) override {
		LuaPushNamedCFunc(L, "Refresh", Refresh);
		LuaPushNamedCFunc(L, "Release", Release);
	}
};

} // namespace

KT1_REGISTER_SYSTEM(HudUnitPanel, 8010, HudUnitPanel)

} // namespace KT1
