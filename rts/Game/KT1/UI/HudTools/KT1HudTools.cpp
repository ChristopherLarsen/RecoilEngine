/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudTools, the visibility panel (owner spec 2026-10-29). The eye button opens a panel with the overlay toggles
// that exist as actions, each with its name, an on/off switch and its key; a click on a row runs the action. Only the eye closes it.
//
// Replaces:   code/LuaUI/Widgets/hud_tools.lua
// Switch:     mod option kt1_hudtools. Unsynced
// Reads:      the key map; WG.hudCamera.Ranges, WG.hudOverlays.Reclaim and Relation (passed), the profile
// Lua:        WG.hudTools { Tool, Refresh, ToolOn, Open, SetOpen }

#include "Game/KT1/Core/HudPanels/TeamColours.h"
#include "Game/KT1/Host/HudActions.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/KT1Register.h"
#include "lib/lua/include/LuaInclude.h"

#include <array>

namespace KT1 {
namespace {

using Core::HudKit::Esc;
using Core::HudKit::Fmt;

constexpr float EVERY = 0.25f;            // DESIGN: seconds
struct Tool { const char *action, *name; };
constexpr std::array TOOLS{Tool{"ranges", "Range rings"}, Tool{"reclaimlabels", "Reclaim values"}, Tool{"relcolours", "Team colours"},
	Tool{"bars", "Health bars"}};
constexpr std::array ROLE_KEYS{"relcol_self", "relcol_ally", "relcol_enemy"};
constexpr std::array ROLE_NAMES{"Your units", "Allied units", "Enemy units"};
constexpr int PASSED = 3;                 // DESIGN: the first three tools' state comes with the step

std::string Label(const std::string& spec) {      // "ctrl+o" -> "Ctrl+O"
	auto out = Core::HudKit::PrettyKey(spec);
	const auto plus = out.rfind('+');
	for (size_t i = plus == std::string::npos ? 0 : plus + 1; i < out.size(); ++i) out[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(out[i])));
	return out;
}

class HudTools final: public HudKit::Panel {
public:
	HudTools(): Panel(PanelInfo("HudTools", "LuaUI/Widgets/hud_tools.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-36, {   // DESIGN: the widget's layer
			{"step", "", "", {"hudCamera.Ranges", "hudOverlays.Reclaim", "hudOverlays.Relation"}},
			{"action", "vispanel", "vispanel"},    // port 18-040: the panel's key
			{"api", "hudTools.Tool", "tool"},
			{"api", "hudTools.Refresh", "refresh"},
			{"api", "hudTools.ToolOn", "toolon"},
			{"api", "hudTools.Open", "isopen"},
			{"api", "hudTools.SetOpen", "open"},
			{"on", "keys", "keys"},
		}};
	}
	void Attach() override {
		OnClick("sc-eye", [this] { SetOpen(!open); });
		drawn.reset();
		Render();
	}
	void Taken() override { since = EVERY; }
	void Update(float dt) override {
		for (int i = 0; i < PASSED; ++i) on[i] = ArgBool(i);
		on[PASSED] = !ProfileIs("bars", false);
		since += dt;
		if (since < EVERY) return;
		since = 0.0f;
		Render();                         // the key map may come after this panel
		Refresh();
	}
	int Event(const std::string& name) override {
		if (name == "isopen") lua_pushboolean(L, open);
		else if (name == "toolon") {
			auto* e = HudKit::El(Fmt("vs-%d", static_cast<int>(ArgNumber(0))));
			lua_pushboolean(L, e != nullptr && e->IsClassSet("on"));
		} else {
			if (name == "tool") Run(static_cast<int>(ArgNumber(0)) - 1);
			else if (name == "open") SetOpen(ArgBool(0));
			else if (name == "vispanel") SetOpen(!open);
			else if (name == "keys") Render();
			else since = EVERY;
			return 0;
		}
		return 1;
	}

private:
	void Run(int tool) {
		if (tool < 0 || tool >= static_cast<int>(TOOLS.size())) return;
		Call("WG.actions.Run", {std::string(TOOLS[tool].action)});
		since = EVERY;
	}
	void SetOpen(bool now) {
		if (now && hidden) return;
		if (now) Call("WG.hudSession.Reveal", {true});
		open = now;
		if (!now) picker = false;
		if (!now) HudKit::Class("rfpanel", "hidden", true);
		Refresh();
	}
	void Refresh() {
		for (size_t i = 0; i < TOOLS.size(); ++i) HudKit::Class(Fmt("vs-%d", static_cast<int>(i) + 1), "on", on[i]);
		HudKit::Class("vispanel", "hidden", !open);
	}
	void Render() {
		std::string rml;
		for (size_t i = 0; i < TOOLS.size(); ++i) {
			const int n = static_cast<int>(i) + 1;
			const auto keys = HudActions::Map().Keys(TOOLS[i].action);
			rml += Fmt("<div class=\"vrow\" id=\"vr-%d\"><span class=\"vname\">%s</span><div class=\"vkey\">%s</div>"
				"<div class=\"vsw\" id=\"vs-%d\"><div class=\"vknob\"></div></div></div>", n, TOOLS[i].name,
				Esc(keys.empty() ? std::string() : Label(keys.front())).c_str(), n);
		}
		if (picker) {
			for (size_t i = 0; i < ROLE_KEYS.size(); ++i) {
				auto current = ProfileString(ROLE_KEYS[i]);
				if (current.empty()) current = "default";
				rml += Fmt("<div class=\"vrow\" id=\"rel-pick-%d\"><span class=\"vname\">%s</span><div class=\"vkey\">%s</div></div>",
					static_cast<int>(i), ROLE_NAMES[i], Esc(current).c_str());
			}
			rml += Fmt("<div class=\"vrow\" id=\"rel-score\"><span class=\"vname\">Scoreboard</span><div class=\"vkey\">%s</div></div>",
				ProfileIs("relcol_score", false) ? "Army" : "Team");
		}
		auto* panel = HudKit::El("vispanel");
		if (panel == nullptr || drawn == rml) return;
		drawn = rml;
		panel->SetInnerRML(rml);
		for (size_t i = 0; i < TOOLS.size(); ++i) {
			const auto id = Fmt("vr-%d", static_cast<int>(i) + 1);
			if (std::string_view(TOOLS[i].action) != "relcolours") {
				OnClick(id, [this, i] { Run(static_cast<int>(i)); });
				continue;
			}
			if (auto* row = HudKit::El(id)) row->SetAttribute("tip", "Right-click to choose team colours");
			On(id, "mousedown", [this, i](const Rml::Dictionary& p) {
				const int button = Rml::Get<int>(p, "button", 0);
				if (button == 0) Run(static_cast<int>(i));
				if (button == 1) { picker = !picker; since = EVERY; }
			});
		}
		if (picker) {
			for (size_t i = 0; i < ROLE_KEYS.size(); ++i) {
				On(Fmt("rel-pick-%d", static_cast<int>(i)), "mousedown", [this, i](const Rml::Dictionary& p) {
					const auto key = ROLE_KEYS[i];
					const bool back = Rml::Get<int>(p, "button", 0) == 1;
					SetProfile(key, std::string(Core::HudPanels::NextChoice(ProfileString(key), back)));
					Call("WG.hud.SaveProfile");
					Call("WG.hudAccess.Apply");
					since = EVERY;
				});
			}
			OnClick("rel-score", [this] {
				SetProfile("relcol_score", ProfileIs("relcol_score", false));
				Call("WG.hud.SaveProfile");
				Call("WG.hudScore.Refresh");
				since = EVERY;
			});
		}
		Refresh();
	}

	std::array<bool, TOOLS.size()> on{};
	std::optional<std::string> drawn;
	float since = EVERY;
	bool open = false, picker = false;
};

} // namespace

KT1_REGISTER_SYSTEM(HudTools, 8087, HudTools)

} // namespace KT1
