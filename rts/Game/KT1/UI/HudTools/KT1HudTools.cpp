/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudTools, the visibility panel (owner spec 2026-10-29). The eye button opens a panel with the overlay toggles
// that exist as actions, each with its name, an on/off switch and its key; a click on a row runs the action. Only the eye closes it.
// Its first row, Strategic view, opens the original's map options window (PAN-141, Core/HudPanels/StrategicView.h).
//
// Replaces:   code/LuaUI/Widgets/hud_tools.lua
// Switch:     mod option kt1_hudtools. Unsynced
// Reads:      the key map; WG.hudCamera.Ranges, WG.hudOverlays.Reclaim and Relation (passed), the profile
// Lua:        WG.hudTools { Tool, Refresh, ToolOn, Open, SetOpen }

#include "Game/KT1/Core/HudPanels/StrategicView.h"
#include "Game/KT1/Core/HudPanels/TeamColours.h"
#include "Game/KT1/Host/HudActions.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/KT1Register.h"
#include "lib/lua/include/LuaInclude.h"

#include <array>
#include <vector>

namespace KT1 {
namespace {

using Core::HudKit::Esc;
using Core::HudKit::Fmt;

constexpr float EVERY = 0.25f;            // DESIGN: seconds
struct Tool { const char *action, *name; };
constexpr std::array TOOLS{Tool{"ranges", "Range rings"}, Tool{"reclaimlabels", "Reclaim values"}, Tool{"relcolours", "Team colours"},
	Tool{"bars", "Health bars"}};
constexpr int ROLE_SLOTS = 8;              // UI-481: the reference exposes eight slots on each side, even in a duel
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
		// The eye drawer is a small scrolling viewport. Give the picker its own movable surface.
		if (!HudKit::El("relpanel")) {
			auto* doc = HudKit::Document();
			auto panel = doc->CreateElement("div");
			panel->SetId("relpanel");
			panel->SetClass("panel", true);
			panel->SetAttribute("style", "position: absolute; right: 12dp; top: 12dp; width: 390dp; max-height: 90%; overflow-y: auto;"
				" padding: 10dp; pointer-events: auto; z-index: 20; background-color: #101920f5;");
			doc->AppendChild(std::move(panel));
		}
		if (!HudKit::El("stratpanel")) {   // PAN-141: centred, as the original's (DESIGN: its size)
			auto* doc = HudKit::Document();
			auto panel = doc->CreateElement("div");
			panel->SetId("stratpanel");
			panel->SetClass("panel", true);
			panel->SetAttribute("style", "position: absolute; left: 50%; top: 40%; width: 240dp; margin-left: -120dp;"
				" padding: 10dp; pointer-events: auto; z-index: 20; background-color: #101920f5;");
			doc->AppendChild(std::move(panel));
		}
		drawn.reset();
		choices.reset();
		views.reset();
		SetPicker(false);
		SetViews(false);
		Render();
	}
	void Taken() override { since = EVERY; }
	void Released() override {
		if (picker) SetPicker(false);
		if (viewsOpen) SetViews(false);
	}
	void Update(float dt) override {
		if (hidden && picker) SetPicker(false);
		if (hidden && viewsOpen) SetViews(false);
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
		if (!now && picker) SetPicker(false);
		if (!now && viewsOpen) SetViews(false);
		if (!now) HudKit::Class("rfpanel", "hidden", true);
		Refresh();
	}
	void Refresh() {
		for (size_t i = 0; i < TOOLS.size(); ++i) HudKit::Class(Fmt("vs-%d", static_cast<int>(i) + 1), "on", on[i]);
		HudKit::Class("vispanel", "hidden", !open);
	}
	void SetPicker(bool show) {
		picker = show;
		HudKit::Class("relpanel", "hidden", !picker);
		if (auto* panel = HudKit::El("relpanel")) panel->SetProperty("display", picker ? "block" : "none");
		since = EVERY;
	}
	void SetViews(bool show) {
		viewsOpen = show;
		HudKit::Class("stratpanel", "hidden", !viewsOpen);
		if (auto* panel = HudKit::El("stratpanel")) panel->SetProperty("display", viewsOpen ? "block" : "none");
		since = EVERY;
	}
	std::optional<bool> Stored(const char* key) const {
		if (ProfileIs(key, true)) return true;
		if (ProfileIs(key, false)) return false;
		return std::nullopt;
	}
	void RenderViews() {   // PAN-141: a group a view, a check a row; a click changes the view at once and saves
		using namespace Core::HudPanels;
		auto* panel = HudKit::El("stratpanel");
		if (!viewsOpen || !panel) return;
		std::string rml = "<div class=\"vrow\"><span class=\"vname\">Strategic view</span><div class=\"vkey\" id=\"sv-close\">Close</div></div>";
		const char* group = "";
		for (size_t i = 0; i < VIEW_ROWS.size(); ++i) {
			const auto& r = VIEW_ROWS[i];
			if (std::string_view(group) != r.group) rml += Fmt("<div class=\"vrow\"><span class=\"vname\">%s</span></div>", group = r.group);
			rml += Fmt("<div class=\"vrow\" id=\"sv-%d\"><span class=\"vname\" style=\"padding-left: 12dp;\">%s</span>"
				"<div class=\"vsw%s\"><div class=\"vknob\"></div></div></div>", static_cast<int>(i), r.label,
				ViewRowOn(r, Stored(r.key)) ? " on" : "");
		}
		if (views == rml) return;
		views = rml;
		panel->SetInnerRML(rml);
		OnClick("sv-close", [this] { SetViews(false); });
		for (size_t i = 0; i < VIEW_ROWS.size(); ++i) {
			OnClick(Fmt("sv-%d", static_cast<int>(i)), [this, i] {
				const auto& r = Core::HudPanels::VIEW_ROWS[i];
				if (r.does == Core::HudPanels::ViewDoes::Action) Call("WG.actions.Run", {std::string(r.key)});
				else if (r.does == Core::HudPanels::ViewDoes::MinimapWindow) Call("WG.hudMinimapWindow.Toggle");
				else {
					SetProfile(r.key, !Core::HudPanels::ViewRowOn(r, Stored(r.key)) != r.inverted);
					Call("WG.hud.SaveProfile");
				}
				since = EVERY;
			});
		}
	}
	void RenderPicker() {
		using namespace Core::HudPanels;
		auto* panel = HudKit::El("relpanel");
		if (!picker || !panel) return;
		std::string rml = "<div class=\"vrow\"><span class=\"vname\">Team colours</span><div class=\"vkey\" id=\"rel-close\">Close</div></div>"
			"<div class=\"vrow\">Ctrl + drag to move. Ctrl + right-click to reset.</div>";
		std::vector<std::string> keys;
		const auto cell = [&](const char* role, int slot, const std::string& title) {
			const auto key = RoleKey(role, slot);
			auto current = ProfileString(key.c_str());
			if (current.empty()) current = "default";
			const auto rgb = RoleColour({}, current, "");
			const auto swatch = current == "default" ? std::string() :
				Fmt("background-color: #%02x%02x%02x;", unsigned(rgb[0] * 255), unsigned(rgb[1] * 255), unsigned(rgb[2] * 255));
			rml += Fmt("<div class=\"vrow\" id=\"rel-pick-%d\" style=\"display: inline-block; width: 47%%; margin-right: 2%%;\""
				" tip=\"Left or right click to cycle colours\"><span class=\"vname\">%s</span><div class=\"vkey\" style=\"width: 62dp;\">%s</div>"
				"<div style=\"float: right; margin-top: 6dp; width: 12dp; height: 12dp; %s\"></div></div>",
				static_cast<int>(keys.size()), title.c_str(), Esc(current).c_str(), swatch.c_str());
			keys.push_back(key);
		};
		cell("self", 0, "You");
		cell("neutral", 0, "Neutral");
		cell("ally", 0, "All allies");
		cell("enemy", 0, "All enemies");
		for (int i = 1; i <= ROLE_SLOTS; ++i) {
			cell("ally", i, Fmt("Ally %d", i));
			cell("enemy", i, Fmt("Enemy %d", i));
		}
		rml += Fmt("<div class=\"vrow\" id=\"rel-score\"><span class=\"vname\">Scoreboard</span><div class=\"vkey\">%s</div></div>"
			"<div class=\"vrow\" id=\"rel-start\"><span class=\"vname\">Enable at match start</span><div class=\"vkey\">%s</div></div>",
			ProfileIs("relcol_score", false) ? "Army" : "Team", ProfileIs("relstart", true) ? "On" : "Off");
		if (choices == rml) return;
		choices = rml;
		panel->SetInnerRML(rml);
		On("rel-close", "click", [this](const Rml::Dictionary& p) {
			if (!Rml::Get(p, "ctrl_key", 0)) SetPicker(false);
		});
		for (size_t i = 0; i < keys.size(); ++i) {
			On(Fmt("rel-pick-%d", static_cast<int>(i)), "mousedown", [this, key = keys[i]](const Rml::Dictionary& p) {
				const int button = Rml::Get<int>(p, "button", 0);
				if (Rml::Get(p, "ctrl_key", 0) || (button != 0 && button != 1)) return;
				SetProfile(key.c_str(), std::string(NextChoice(ProfileString(key.c_str()), button == 1)));
				Call("WG.hud.SaveProfile");
				Call("WG.hudAccess.Apply");
				since = EVERY;
			});
		}
		On("rel-score", "click", [this](const Rml::Dictionary& p) {
			if (Rml::Get(p, "ctrl_key", 0)) return;
			SetProfile("relcol_score", ProfileIs("relcol_score", false));
			Call("WG.hud.SaveProfile");
			Call("WG.hudScore.Refresh");
			since = EVERY;
		});
		On("rel-start", "click", [this](const Rml::Dictionary& p) {
			if (Rml::Get(p, "ctrl_key", 0)) return;
			SetProfile("relstart", !ProfileIs("relstart", true));
			Call("WG.hud.SaveProfile");
			since = EVERY;
		});
	}
	void Render() {
		RenderPicker();
		RenderViews();
		std::string rml = "<div class=\"vrow\" id=\"vr-views\" tip=\"Main view and overview map options\"><span class=\"vname\">"
			"Strategic view</span><div class=\"vkey\"></div></div>";   // PAN-141: the original's first overlay button
		for (size_t i = 0; i < TOOLS.size(); ++i) {
			const int n = static_cast<int>(i) + 1;
			const auto keys = HudActions::Map().Keys(TOOLS[i].action);
			rml += Fmt("<div class=\"vrow\" id=\"vr-%d\"><span class=\"vname\">%s</span><div class=\"vkey\">%s</div>"
				"<div class=\"vsw\" id=\"vs-%d\"><div class=\"vknob\"></div></div></div>", n, TOOLS[i].name,
				Esc(keys.empty() ? std::string() : Label(keys.front())).c_str(), n);
		}
		auto* panel = HudKit::El("vispanel");
		if (panel == nullptr || drawn == rml) return;
		drawn = rml;
		panel->SetInnerRML(rml);
		OnClick("vr-views", [this] { SetViews(!viewsOpen); });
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
				if (button == 1) SetPicker(!picker);
			});
		}
		Refresh();
	}

	std::array<bool, TOOLS.size()> on{};
	std::optional<std::string> drawn, choices, views;
	float since = EVERY;
	bool open = false, picker = false, viewsOpen = false;
};

} // namespace

KT1_REGISTER_SYSTEM(HudTools, 8087, HudTools)

} // namespace KT1
