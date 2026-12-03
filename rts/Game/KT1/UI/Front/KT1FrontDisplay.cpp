/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: FrontDisplay (version 1, LUA-FREE FRONT). Keeps the window on a display: each second a window mostly off
// every display moves to the primary one, in its mode; when the layout changes a borderless window is fitted to its display again.
// At the start it logs the displays and the window ([DISPLAY] lines), migrates an old preset and gives a first start
// (KardashevGfxPreset=auto) the recommended preset.
//
// Replaces:   code/LuaUI/Widgets/gfx_display.lua, LuaUI/lib/display.lua, gfx_presets.lua
// Switch:     mod option kt1_frontdisplay = 0 (default) / 1; family front (kt1_fam_front). Unsynced; nothing is drawn headless.
// Lua:        Spring.KT1.FrontDisplay.On
// Doc:        game-build docs/engine/rules/front.md

#include "FrontVideo.h"

#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/KT1Register.h"
#include "System/Log/ILog.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1 {
namespace {

namespace F = Core::Front;

constexpr char NAME[] = "FrontDisplay";
constexpr float EVERY = 1.0f;                // DESIGN (2026-10-27): seconds between checks
constexpr float PERCENT = 100.0f;            // DESIGN: percent of a share

int Percent(float share) { return static_cast<int>(share * PERCENT + 0.5f); }   // DESIGN: to the nearest
std::string Text(const F::Box& b) { return std::to_string(b.w) + "x" + std::to_string(b.h) + " at " + std::to_string(b.x) + "," + std::to_string(b.y); }
std::string Text(const F::Recommendation& r) {
	std::string out;
	for (const auto& reason: r.reasons) {
		out += (out.empty() ? "" : ", ") + reason.code;
		for (const int arg: reason.args) out += " " + std::to_string(arg);
	}
	return out;
}

class FrontDisplay final: public Rule, public DrawSystem {
public:
	FrontDisplay(): Rule({NAME, 1, false, "LuaUI/Widgets/gfx_display.lua", false}) {}

	void Start() override {
		if (SwitchMode() == Mode::On) DrawPhases::Add(this);
	}
	void PushLua(lua_State* L) override {
		lua_pushboolean(L, SwitchMode() == Mode::On);
		lua_setfield(L, -2, "On");              // DESIGN: the table under the value
	}

	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return PhaseBit(DrawPhase::Update); }
	int Order() const override { return -100; }   // DESIGN: the widget's layer
	bool Active() const override { return Enabled() && SwitchMode() == Mode::On; }
	void Kill() override {}
	void Draw(const DrawContext&) override {
		const float now = HudKit::Now();
		if (layout.empty()) {
			next = now + EVERY;
			return Open();
		}
		if (now < next) return;
		next = now + EVERY;
		const auto displays = Front::Video::Displays();
		const auto seen = displays.Signature();
		if (seen.empty() || seen == layout) return Check("check", displays, false);
		LOG("[DISPLAY] display layout changed: %s -> %s", layout.c_str(), seen.c_str());
		layout = seen;
		Check("layout change", displays, true);
	}

private:
	void Open() {
		const auto displays = Front::Video::Displays();
		for (const auto& d: displays.list) {
			const auto scale = d.scale > 0.0f ? std::to_string(Percent(d.scale)) + " %" : std::string("scale not reported");
			const auto largest = d.modes.empty() ? std::string() : ", largest " + std::to_string(d.modes[0].w) + "x" + std::to_string(d.modes[0].h) + "@" + std::to_string(d.modes[0].hz) + " Hz";
			LOG("[DISPLAY] display %d \"%s\" %s, usable %dx%d, %s, %d modes%s", d.index, d.name.c_str(), Text(d.box).c_str(), d.usable.w, d.usable.h, scale.c_str(),
				static_cast<int>(d.modes.size()), largest.c_str());
		}
		const auto hw = Front::Video::Hardware();
		const auto& presets = Front::Video::Presets();
		const auto window = Front::Video::Window(displays);
		LOG("[DISPLAY] window %s %s on display %d, %d %% on a display; preset %s", window.mode.c_str(), Text(window.box).c_str(), window.display, Percent(window.share),
			presets.Current(hw).c_str());
		layout = displays.Signature();
		if (layout.empty()) layout = "none";
		if (presets.Migrate(hw) == F::Presets::Migration::Migrated) LOG("[GFX] migrated ultra -> high (old recommender)");
		if (HudMatch::Config("KardashevGfxPreset") == "auto") {
			const auto best = F::Presets::Recommend(hw);
			presets.Apply(best.preset, hw, false);
			LOG("[DISPLAY] first start: preset %s for this computer (%s); all of it applies at the next start", best.preset.c_str(), Text(best).c_str());
		}
		Check("start", displays, false);
	}
	void Check(const char* reason, const F::Displays& displays, bool refit) {
		const auto window = Front::Video::Window(displays);
		auto plan = displays.Rescue(window);
		const char* why = "window off the displays";
		if (!plan && refit) {
			plan = displays.Refit(window);
			why = "borderless window no longer covers its display";
		}
		if (!plan) return;
		Front::Video::Write(F::Displays::Keys(*plan));
		LOG("[DISPLAY] %s (%s): %s %s, %d %% on a display; now %s on display %d, %s", why, reason, window.mode.c_str(), Text(window.box).c_str(), Percent(window.share),
			plan->mode.c_str(), plan->display, Text(plan->box).c_str());
	}

	std::string layout;
	float next = 0.0f;
};

} // namespace

KT1_REGISTER_SYSTEM(FrontDisplay, 8204, FrontDisplay)

} // namespace KT1
