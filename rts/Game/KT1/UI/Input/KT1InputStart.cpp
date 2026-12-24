/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Start view (code/LuaUI/Widgets/cam_start_wide.lua; owner 2026-11-11 to 13): the match starts on the whole map, held until the
// start-up camera switches are past, and at game frame 1 the view glides to the player's commander. A wheel turn before then
// cancels the glide; a test run keeps the camera where its case puts it.

#include <algorithm>
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Host/HudSites.h"
#include "Game/KT1/Host/InputReads.h"
#include "Game/KT1/KT1Register.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1 {
namespace {

namespace M = HudMatch;
namespace U = HudUnits;

constexpr char NAME[] = "InputStart";
constexpr int HELD = 5;                   // DESIGN: the frame of 30 a second after the start-up camera switches
constexpr float GIVE_UP = 3.0f;           // DESIGN: seconds
constexpr float GLIDE = 1.5f;             // DESIGN: seconds
constexpr float OPENING_WIDTH = 40.0f;    // PARITY: measured visible width at the opening commander, in map units

class InputStart final: public HudKit::Panel {
public:
	InputStart(): Panel(PanelInfo(NAME, "LuaUI/input/input_start.lua (cam_start_wide)")) {}

protected:
	HudKit::Entry Doors() const override {
		if (SwitchMode() != Mode::On) return {};
		return {10, {{"step", "", ""}, {"start", "", "start"}, {"callin", "DrawGenesis", "frame"}, {"callin", "MouseWheel", "wheel"}}};   // DESIGN: the widget's layer
	}
	void Update(float) override {
		if (over) return;
		const int f = M::Frame();
		if (!done) {
			const bool ok = Wide();
			if (!ok && f > Core::Rate::Steps(GIVE_UP)) over = true;
			if (ok && f >= Core::Rate::Of30(HELD)) done = true;
		}
		if (glide && !glided && f >= 1) {
			glided = done = true;
			if (!cancelled) ToCommander(f);
		}
		if (done && (glided || !glide)) over = true;
	}
	int Event(const std::string& name) override {
		if (name == "start") {
			const bool test = M::ModOption("m0_autotest") == "1";
			const auto wish = M::ModOption("cam_start_glide");
			glide = M::ModOption("kt1_showcase") != "1" && (wish == "1" || (!test && wish != "0"));
			over = M::ModOption("perf_test") == "1" && M::ModOption("cam_start_wide") != "1";
		}
		if (name == "start" || name == "frame") {
			if (!over && !done && M::Frame() < Core::Rate::Of30(HELD)) Wide();
			return 0;
		}
		cancelled = true;                  // the wheel
		lua_pushboolean(L, false);
		return 1;
	}

private:
	static std::optional<float> Field(const M::Camera& c, const char* key) {
		const auto found = c.state.find(key);
		return found == c.state.end() ? std::nullopt : std::optional<float>(found->second);
	}
	static bool Wide() {
		const auto camera = M::CameraState();
		const auto most = Field(camera, "dMax");
		if (camera.name != "kardashev" || !most) return false;
		if (Field(camera, "trackMode").value_or(0.0f) > 0.0f) Input::SetCamera({{"track", 0.0f}});
		Input::SetCamera({{"dist", *most}, {"u", 1.0f}, {"uTarget", 1.0f}, {"track", 0.0f}});
		return true;
	}
	void ToCommander(int frame) {
		const auto units = U::OfTeam(M::MyTeam());
		int unit = units.empty() ? -1 : units.front();
		for (const int u: units) if (const auto* d = U::Of(L, u); d != nullptr && d->CommandUnit()) {
			unit = u;
			break;
		}
		const auto camera = M::CameraState();
		const auto least = Field(camera, "zoomMin"), most = Field(camera, "zoomMax");
		const auto at = unit < 0 ? std::nullopt : HudSites::Place(L, unit);
		if (!at || !least || !most) return;
		const float width = std::clamp(OPENING_WIDTH, *least, *most);
		Input::SetCamera({{"px", at->x}, {"pz", at->z}, {"zoom", width}, {"track", 0.0f}}, GLIDE);
		Call("Spring.Echo", {"[CAMSTART] zoom to commander " + std::to_string(unit) + " at width " + HudKit::Number(width, "%.0f") + ", game frame " + std::to_string(frame)});
	}

	bool glide = true, done = false, glided = false, cancelled = false, over = false;
};

} // namespace

KT1_REGISTER_SYSTEM(InputStart, 8304, InputStart)

} // namespace KT1
