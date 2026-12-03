/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U04: the converter readout (code/LuaUI/Widgets/hud_converter.lua). Step argument: collapsed.

#include "Game/KT1/Host/HudConverterReads.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/KT1Register.h"
#include "lib/lua/include/LuaInclude.h"
#include "lib/lua/include/LuaUser.h"

#include <cmath>
#include <string>

namespace KT1 {
namespace {

namespace Panel = Core::HudConverter;
constexpr char NAME[] = "HudConverter";
constexpr float REFRESH = 0.5f;           // DESIGN: seconds, as the Lua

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

class HudConverter final: public HudKit::Panel {
public:
	HudConverter(): HudKit::Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_converter.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-39, {   // DESIGN: the widget's layer
			{"api", "hudConverter.Refresh", "refresh"},
			{"action", "convpanel", "collapse"},
		}};
	}
	void Taken() override {
		lastMarkup.clear();
		since = REFRESH;
	}
	void Update(float dt) override {
		const bool now = ArgNil(0) ? collapsed : ArgBool(0);
		since = now == collapsed ? since + dt : REFRESH;
		collapsed = now;
		if (since >= REFRESH) Refresh();
	}
	int Event(const std::string& name) override {
		if (name == "refresh") Refresh();
		if (name == "collapse") {
			collapsed = !collapsed;
			since = REFRESH;
		}
		if (name != "counts") return 0;
		lua_pushnumber(L, counts.active);
		lua_pushnumber(L, counts.inactive);
		lua_pushnumber(L, counts.need);
		lua_pushnumber(L, counts.used);
		lua_pushnumber(L, counts.made);
		return 5;                         // DESIGN: the five counts
	}

private:
	void Refresh() {
		since = 0.0f;
		const auto view = ReadHudConverters(L);
		if (!view) return;
		counts = view->counts;
		Show("converter", counts.Visible(collapsed, view->spectating));
		if (!counts.Any()) return;
		auto markup = Markup(counts);
		if (markup == lastMarkup) return;
		if (auto* e = HudKit::El("converter")) e->SetInnerRML(markup);
		lastMarkup = std::move(markup);
	}

	Core::HudConverter::Readout counts;
	std::string lastMarkup;
	bool collapsed = false;
	float since = REFRESH;
};

} // namespace

KT1_REGISTER_SYSTEM(HudConverter, 8020, HudConverter)

} // namespace KT1
