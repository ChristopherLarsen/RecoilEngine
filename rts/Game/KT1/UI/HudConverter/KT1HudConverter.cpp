/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U04: the converter readout (code/LuaUI/Widgets/hud_converter.lua). Step argument: collapsed.

#include "Game/KT1/Host/HudConverterReads.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/UI/HudHost/HudDocument.h"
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

// PARITY:UI21 (massfabs.lua:122-127): a tooltip on every figure, in our words. The rows stay and only their figures change, so a
// tooltip does not go when a figure does.
constexpr char ROWS[] = "<div class=\"panel-title\">Converters</div>"
	"<div class=\"cv-row\"><span id=\"cv-on\" tip=\"Converters running\" tipdesc=\"They turn power into material.\"></span>, "
	"<span id=\"cv-off\" tip=\"Converters switched off\" tipdesc=\"They use no power and make no material.\"></span></div>"
	"<div class=\"cv-row ic-r2\"><span id=\"cv-need\" tip=\"Power to run them all\" tipdesc=\"What every converter would use, the ones switched off too.\"></span>, "
	"<span id=\"cv-used\" tip=\"Power in use\" tipdesc=\"What the running converters use now.\"></span></div>"
	"<div class=\"cv-row ic-r1\"><span id=\"cv-made\" tip=\"Material made\" tipdesc=\"What the running converters add to your income.\"></span></div>";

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
		if (Bulkhead()) return;           // its figures are in the box over the resources (HudEconomy)
		Show("converter", counts.Visible(collapsed, view->spectating));
		if (!counts.Any()) return;
		if (HudKit::El("cv-on") == nullptr) if (auto* e = HudKit::El("converter")) e->SetInnerRML(ROWS);
		HudKit::Text("cv-on", std::to_string(counts.active) + " active");
		HudKit::Text("cv-off", std::to_string(counts.inactive) + " off");
		HudKit::Text("cv-need", "Power to run all " + Format(counts.need) + "/s");
		HudKit::Text("cv-used", "using " + Format(counts.used) + "/s");
		HudKit::Text("cv-made", "Material made " + Format(counts.made) + "/s");
	}

	Core::HudConverter::Readout counts;
	bool collapsed = false;
	float since = REFRESH;
};

} // namespace

KT1_REGISTER_SYSTEM(HudConverter, 8020, HudConverter)

} // namespace KT1
