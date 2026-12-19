/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Esc, last in line (code/LuaUI/Widgets/hud_esc.lua). The attack-move state labels are gone (bug-red-unit-text): the original draws no text under units.
// What reaches this panel's Esc: an armed order is cancelled (the selection stays), else the selection is cleared, else nothing (UIA-100).

#include "Game/KT1/Host/InputReads.h"
#include "Game/KT1/KT1Register.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1 {
namespace {

namespace M = HudMatch;
namespace U = HudUnits;

constexpr char NAME[] = "InputKeys";
constexpr int ESCAPE = 27;                // DESIGN: the key

class InputKeys final: public HudKit::Panel {
public:
	InputKeys(): Panel(PanelInfo(NAME, "LuaUI/input/input_keys.lua (hud_esc)")) {}

protected:
	HudKit::Entry Doors() const override {
		if (SwitchMode() != Mode::On) return {};
		return {1000, {{"step", "", ""}, {"callin", "KeyPress", "key"}}};   // DESIGN: the widget's layer
	}
	void Update(float) override {}
	int Event(const std::string& name) override {
		if (name != "key") return 0;
		lua_pushboolean(L, Key());
		return 1;
	}

private:
	bool Key() {
		if (static_cast<int>(ArgNumber(0)) != ESCAPE) return false;
		const auto keys = U::Keys();
		if (keys.ctrl || keys.shift || keys.alt || ArgBool(1)) return false;
		if (U::ActiveId().value_or(0) != 0) {
			Input::Disarm();
			return true;
		}
		if (M::Selection().empty()) return false;
		U::Select(L, {});
		return true;
	}
};

} // namespace

KT1_REGISTER_SYSTEM(InputKeys, 8301, InputKeys)

} // namespace KT1
