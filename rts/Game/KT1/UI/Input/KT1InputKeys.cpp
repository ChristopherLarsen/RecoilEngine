/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Esc, last in line, and the attack-move state lines (code/LuaUI/Widgets/hud_esc.lua, hud_amove_state.lua). What reaches this
// panel's Esc: an armed order is cancelled (the selection stays), else the selection is cleared, else nothing (UIA-100).

#include "Game/KT1/Host/HudDraw.h"
#include "Game/KT1/Host/HudSites.h"
#include "Game/KT1/Host/InputReads.h"
#include "Game/KT1/KT1Register.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1 {
namespace {

namespace M = HudMatch;
namespace U = HudUnits;

constexpr char NAME[] = "InputKeys";
constexpr int ESCAPE = 27;                // DESIGN: the key
constexpr int MOST = 12;                  // DESIGN: at most this many labels
constexpr float FONT = 12.0f;             // DESIGN (ask 10: small): pixels
constexpr float DROP = 28.0f;             // DESIGN: pixels under the unit
constexpr HudDraw::Rgba FIGHTING{1.0f, 0.55f, 0.45f, 0.95f}, HALTED{1.0f, 0.85f, 0.3f, 0.95f};   // DESIGN

class InputKeys final: public HudKit::Panel {
public:
	InputKeys(): Panel(PanelInfo(NAME, "LuaUI/input/input_keys.lua (hud_esc, hud_amove_state)")) {}

protected:
	HudKit::Entry Doors() const override {
		if (SwitchMode() != Mode::On) return {};
		return {1000, {{"step", "", ""}, {"callin", "KeyPress", "key"}, {"callin", "DrawScreen", "draw"}}};   // DESIGN: the widget's layer
	}
	void Update(float) override {}
	int Event(const std::string& name) override {
		if (name == "draw") Labels();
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
	void Labels() {
		int n = 0;
		for (const int u: M::Selection()) {
			const auto state = U::Rule(u, "amove_state");
			if (state != 1.0f && state != 2.0f) continue;   // DESIGN: 1 fighting, 2 halted
			const auto at = HudSites::Place(L, u);
			if (!at) continue;
			const auto screen = Input::ToScreen(*at);
			if (!screen) continue;
			const bool fights = state == 1.0f;
			HudDraw::Text((fights ? "Fighting " : "Halted: ") + Name(U::Rule(u, "amove_target")), screen->x, screen->y - DROP, FONT, fights ? FIGHTING : HALTED, HudDraw::Align::Centre);
			if (++n >= MOST) break;
		}
		HudDraw::End();
	}
	std::string Name(std::optional<float> target) const {
		const auto facts = target ? U::Seen(static_cast<int>(*target)) : U::Facts{};
		const auto* d = facts.valid && facts.def != 0 ? U::Find(facts.def) : nullptr;
		if (d == nullptr) return "enemy";
		return d->title.empty() ? d->name : d->title;
	}
};

} // namespace

KT1_REGISTER_SYSTEM(InputKeys, 8301, InputKeys)

} // namespace KT1
