/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The HUD's Yes and No dialog (code/LuaUI/Widgets/hud_confirm.lua; UI-SPEC 5.9.6, 6.13): Enter or Yes runs the action, Esc, No or
// a click outside declines. The action is the asker's: LuaUI/lib/hud_native_data.lua keeps it, WG.hudConfirm.Run runs or drops it.

#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/KT1Register.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1 {
namespace {

constexpr char NAME[] = "InputDialog";
constexpr int ENTER = 13;                 // DESIGN: the key

class InputDialog final: public HudKit::Panel {
public:
	InputDialog(): Panel(PanelInfo(NAME, "LuaUI/input/input_dialog.lua (hud_confirm)")) {}

protected:
	HudKit::Entry Doors() const override {
		if (SwitchMode() != Mode::On) return {};
		return {-38, {                    // DESIGN: after the HUD core
			{"step", "", ""},
			{"lua", "confirm", ""},
			{"intercept", "confirm", "key"},
			{"api", "hudConfirm.Yes", "yes"},
			{"api", "hudConfirm.No", "no"},
			{"api", "hudConfirm.Open", "open"},
		}};
	}
	void Attach() override {
		OnClick("confirm-yes", [this] { Close(true); });
		OnClick("confirm-no", [this] { Close(false); });
	}
	void Update(float) override {}
	int Event(const std::string& name) override {
		if (name == "ask") {
			asked = true;
			HudKit::Text("confirm-text", Core::HudKit::Esc(ArgString(0)));
			Call("WG.hudNative.OpenModal", {std::string(NAME), std::string("confirm"), std::string("no")});
		} else if (name == "yes") Close(true);
		else if (name == "no") Close(false);
		else if (name == "open") {
			lua_pushboolean(L, asked);
			return 1;
		} else if (name == "key") {
			const bool taken = asked && static_cast<int>(ArgNumber(0)) == ENTER;
			if (taken) Close(true);
			lua_pushboolean(L, taken);
			return 1;
		}
		return 0;
	}

private:
	void Close(bool run) {
		asked = false;
		Call("WG.hudModal.Closed", {std::string("confirm")});
		Call("WG.hudConfirm.Run", {run});
	}
	bool asked = false;
};

} // namespace

KT1_REGISTER_SYSTEM(InputDialog, 8303, InputDialog)

} // namespace KT1
