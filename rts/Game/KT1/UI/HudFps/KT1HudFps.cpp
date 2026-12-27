/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudFps (Q111). A system button shows the frame rate; a click opens the last 60 s as a bar graph, one bar a
// second, with the least and the mean, and (option "fpssim") the simulation speed. Option "showfps" (default on) shows the button.
//
// Replaces:   code/LuaUI/Widgets/hud_fps.lua
// Switch:     mod option kt1_hudfps. Unsynced
// Reads:      the frames of its own steps, the game speed
// Lua:        WG.hudFps { Open, SetOpen, Refresh, Bars }

#include "Game/KT1/Core/HudPanels/Fps.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/UI/HudHost/HudDocument.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1 {
namespace {

namespace P = Core::HudPanels;
namespace M = HudMatch;
using Core::HudKit::Fmt;
using HudKit::Class;

constexpr int BARS = 60;                  // DESIGN: seconds
constexpr int HEIGHT = 60;                // DESIGN: dp, the graph's
constexpr float LOW = 0.5f * 60.0f;              // PLACEHOLDER (playtest): below this the number turns amber
int Whole(float v) { return static_cast<int>(std::floor(v + 0.5f)); }   // DESIGN: rounding

class HudFps final: public HudKit::Panel {
public:
	HudFps(): Panel(PanelInfo("HudFps", "LuaUI/Widgets/hud_fps.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-38, {   // DESIGN: the widget's layer
			{"api", "hudFps.Open", "isopen"},
			{"api", "hudFps.SetOpen", "open"},
			{"api", "hudFps.Toggle", "graph"},
			{"api", "hudFps.Refresh", "refresh"},
			{"api", "hudFps.Bars", "bars"},
			{"on", "hidden", "hide"},
			{"api", "fpsCounter.Enabled", "enabled"},   // the checks' (was LuaUI/Widgets/ui_fps.lua, whose text this button replaced)
			{"api", "fpsCounter.Fps", "rate"},
			{"api", "fpsCounter.Text", "text"},
			{"api", "fpsCounter.Drawn", "steps"},
			{"api", "fpsCounter.TextDrawn", "texts"},
			{"api", "fpsCounter.Set", "set"},
			{"action", "togglefps", "toggle"},   // REQ audit-hotkeys 2026-12-19: the original's show-fps key (NumSlash)
		}};
	}
	void Attach() override {
		std::string rml;
		for (int i = 0; i < BARS; ++i) rml += "<div class=\"fgb\"></div>";
		HudKit::Text("fg-bars", rml);
		shown.assign(BARS, -1);
		OnClick("sc-fps", [this] {
			Cue("fps_toggle");
			SetOpen(!open);
		});
	}
	void Taken() override {
		Show();
		Refresh();
	}
	void Update(float dt) override {
		++frames;
		if (On() && !hidden) ++steps;
		since += dt;
		if (since < 1.0f) return;
		samples.push_back(static_cast<float>(frames) / since);
		if (samples.size() > BARS) samples.erase(samples.begin());
		frames = 0;
		since = 0.0f;
		Show();
		Refresh();
	}
	int Event(const std::string& name) override {
		if (name == "isopen") {
			lua_pushboolean(L, open);
			return 1;
		}
		if (name == "bars") {
			lua_newtable(L);
			for (int i = 0; i < BARS; ++i) {
				lua_pushinteger(L, std::max(0, shown[i]));
				lua_rawseti(L, -2, i + 1);
			}
			return 1;
		}
		if (name == "enabled" || name == "rate" || name == "steps" || name == "texts" || name == "text") return Check(name);
		if (name == "graph" || (name == "toggle" && Bulkhead())) SetOpen(!open);   // Bulkhead has no button to show or hide
		else if (name == "toggle") {
			SetProfile("showfps", !On());
			Call("WG.hud.SaveProfile");
			Show();
		} else if (name == "set") {
			SetProfile("showfps", ArgBool(0));
			Call("WG.hud.SaveProfile");
		} else if (name == "open") SetOpen(ArgBool(0));
		else if (name == "hide") {
			Show();
			SetOpen(open);
		} else if (name == "refresh") {
			Show();
			Refresh();
		}
		return 0;
	}

private:
	int Check(const std::string& name) {
		const float rate = samples.empty() ? 0.0f : samples.back();
		if (name == "enabled") lua_pushboolean(L, On());
		else if (name == "rate") lua_pushnumber(L, rate);
		else if (name == "text") {
			const auto main = Fmt("%d FPS", Whole(rate)), small = M::Paused() ? std::string("paused") : Fmt("%.1fx", M::ActualSpeed());
			lua_pushlstring(L, main.data(), main.size());
			lua_pushlstring(L, small.data(), small.size());
			return 2;                              // DESIGN: results
		} else lua_pushinteger(L, name == "steps" ? steps : 0);
		return 1;
	}
	bool On() const { return Bulkhead() || !ProfileIs("showfps", false); }
	void Cue(const char* name) { Call("WG.sound.UI", {std::string(name)}); }   // docs/audio/MANIFEST.md
	void Show() {
		Class("sc-fps", "hidden", !On() || hidden);
		if (!On() && open) SetOpen(false);
	}
	void SetOpen(bool on) {
		const bool was = open;
		open = on && On() && !hidden;
		if (open != was) Cue(open ? "fps_graph_open" : "fps_graph_close");
		Class("fpsgraph", "hidden", !open);
		Class("sc-fps", "on", open);
		if (!open) return;
		shown.assign(BARS, -1);
		Refresh();
	}
	void Refresh() {
		const bool some = !samples.empty();
		const int now = some ? Whole(samples.back()) : 0;
		HudKit::Text("sc-fps", some ? std::to_string(now) : "--");
		Class("sc-fps", "low", some && samples.back() < LOW);
		if (!open) return;
		const auto heights = P::FpsBars(samples, BARS, HEIGHT);
		auto* bars = HudKit::El("fg-bars");
		for (int i = 0; bars != nullptr && i < std::min(BARS, bars->GetNumChildren()); ++i) {
			if (shown[i] == heights[i]) continue;
			shown[i] = heights[i];
			bars->GetChild(i)->SetProperty("border-bottom-width", Fmt("%ddp", heights[i]));
		}
		const auto range = P::LeastAndMean(samples);
		HudKit::Text("fg-now", some ? Fmt("%d FPS", now) : "");
		HudKit::Text("fg-stats", range ? Fmt("Last minute: min %d · avg %d", Whole(range->first), Whole(range->second)) : "");
		const bool sim = ProfileIs("fpssim", true);
		Class("fg-sim", "hidden", !sim);
		if (sim) HudKit::Text("fg-sim", M::Paused() ? std::string("Simulation paused") : Fmt("Simulation speed %.2fx", M::ActualSpeed()));
	}

	std::vector<float> samples;           // the newest BARS seconds, oldest first
	std::vector<int> shown = std::vector<int>(BARS, -1);   // the bars' heights as written
	int frames = 0, steps = 0;            // steps: with the button shown
	float since = 0.0f;
	bool open = false;
};

} // namespace

KT1_REGISTER_SYSTEM(HudFps, 8085, HudFps)

} // namespace KT1
