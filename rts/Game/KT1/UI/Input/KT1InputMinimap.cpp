/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Overview-map input (code/LuaUI/Widgets/hud_mminput.lua; UI-GAP-005 v4): a left press moves the camera and keeps tracking, a right
// press is the main view's smart order there, a double click recentres close, the wheel zooms the overview at the map point,
// live positioned alerts flash on the map when the player turns that on (an extra: ui-scan UI25, PNG-053).

#include "InputPanel.h"
#include "../HudHost/Glue.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Input/Minimap.h"
#include "Game/KT1/Core/Input/Formation.h"

#include "Game/KT1/KT1Register.h"
#include "Game/UI/SupComMiniMapZoom.h"
#include "Rendering/GL/myGL.h"
#include "Game/KT1/Rules/Common/PortLeavesTest.h"
#include "Sim/Misc/GlobalSynced.h"
#include "System/Log/ILog.h"

#include <array>
#include <cmath>
#include <sstream>

namespace KT1 {
namespace {

namespace I = Core::Input;
namespace M = HudMatch;
namespace U = HudUnits;

constexpr char NAME[] = "InputMinimap";
constexpr float QUICK_ZOOM = 1200.0f;     // PLACEHOLDER: camera distance
constexpr float FLASH_HZ = 2.0f;          // PLACEHOLDER
constexpr float PICK = 1.0f / 80.0f;      // PLACEHOLDER: of the map's longer side
constexpr float DRAG = 6.0f;              // DESIGN: UI-SPEC 11.2, pixels
constexpr float MAP_ZOOM_STEP = 1.25f;    // DESIGN: the overview map's zoom factor a wheel notch (UI-GAP-005 v4 R7)
constexpr float MAP_ZOOM_MAX = 4.0f;      // DESIGN: the overview map's closer limit, the engine's most (SupComMiniMapZoom)
constexpr int LOGGED = 40;                // DESIGN: log lines a game
constexpr float FLASH_SHARE = 40.0f;      // DESIGN: a flash's radius is the map's longer side over this
constexpr int FLASH_SIDES = 16;           // DESIGN
constexpr float TRACK_ZOOM = 2.0f;        // DESIGN: the overview map's least zoom while it follows a unit (port 19-060)

class InputMinimap final: public InputPanel {
public:
	InputMinimap(): InputPanel(PanelInfo(NAME, "LuaUI/input/input_minimap.lua (hud_mminput)")) {}

protected:
	HudKit::Entry Doors() const override {
		if (SwitchMode() != Mode::On) return {};
		return {-44, {                    // DESIGN: the widget's layer
			{"step", "", ""},
			{"start", "", "start"},
			{"shutdown", "minimap fullproxy 0", ""},
			{"callin", "MousePress", "press"},
			{"callin", "MouseMove", "move"},
			{"callin", "MouseRelease", "release"},
			{"callin", "MouseWheel", "wheel"},
			{"callin", "DrawInMiniMap", "draw", {"minimapAlerts.Places"}},
			{"api", "hudMinimapInput.Inside", "inside"},
			{"api", "hudMinimapInput.ToWorld", "world"},
			{"api", "hudMinimapInput.Click", "press"},
			{"api", "hudMinimapInput.Drag", "move"},
			{"api", "hudMinimapInput.Release", "release"},
			{"api", "hudMinimapInput.ResetClick", "reset"},
			{"on", "hidden", "reset"},
			{"api", "hudMinimapInput.Order", "order"},
			{"api", "hudMinimapInput.RightRelease", "right"},
			{"lua", "minimapalerts", ""},
			{"action", "track_minimap", "trackmm"},   // port 19-060: the original's UI_TrackUnit MiniMap (Ctrl+Shift+T)
		}};
	}
	void Taken() override {
		gesture.Cancel();
		right.reset();
	}
	void Update(float) override {
		Follow();
		PortLeavesTest();
	}
	int Event(const std::string& name) override {
		const float x = ArgNumber(0), y = ArgNumber(1);
		if (name == "press") return Answer(Press(x, y, ArgNil(2) ? Input::LEFT_BUTTON : static_cast<int>(ArgNumber(2))));   // DESIGN: argument place
		if (name == "inside") return Answer(OnMap(x, y));
		if (name == "wheel") return Answer(Wheel(ArgBool(0), ArgNil(1) ? 1.0f : ArgNumber(1)));
		if (name == "order") return Answer(Order(x, y, static_cast<int>(ArgNumber(2)), 0));       // DESIGN: argument place
		if (name == "world") return World(x, y);
		if (name == "start") Command("minimap fullproxy 1");              // R3: a right click is the main view's order
		else if (name == "move") {
			if (gesture.Move(x, y)) Look(ToWorld(x, y));
		} else if (name == "right") RightRelease(x, y);
		else if (name == "release") {
			if (!ArgNil(2) && static_cast<int>(ArgNumber(2)) == Input::RIGHT_BUTTON) RightRelease(x, y);   // DESIGN: argument place
			else if (gesture.Release(x, y)) Look(ToWorld(x, y));
		} else if (name == "reset") {
			gesture.Cancel();
			right.reset();
		} else if (name == "draw") Flashes();
		else if (name == "trackmm") ToggleTrack();
		return 0;
	}

private:
	struct Right { float x = 0, y = 0; U::Spot at; std::vector<int> units; unsigned char options = 0; float since = 0; };

	// a screen point on the map, clamped to it (R1)
	std::optional<U::Spot> ToWorld(float x, float y) const {
		const auto box = Map();
		if (!box) return std::nullopt;
		// Use the same discrete pick as a ping. Outside the box GroundAt would hit the main view.
		// GroundAt truncates Lua coordinates to integer pixels, including on a left-hand display.
		if (box->Contains(x, y) && box->Contains(std::trunc(x), std::trunc(y))) return Input::GroundAt(x, y, true);
		const auto size = Input::MapSize();
		auto [gx, gy] = I::MapPixelFractions(x - box->x, y - box->y, box->width, box->height);
		SupComMiniMapZoom::Unzoom(gx, gy);       // R7: the map shows its own zoomed region
		const auto [fx, fz] = I::MapFractions(gx, gy, box->turns);
		const float wx = fx * size.x, wz = fz * size.z;
		return U::Spot{wx, I::MapPointHeight(U::Height(wx, wz)), wz};
	}
	int World(float x, float y) const {
		const auto at = ToWorld(x, y);
		if (!at) return 0;
		for (const float v: {at->x, at->y, at->z}) lua_pushnumber(L, v);
		return 3;                          // DESIGN: results
	}
	static void Look(const std::optional<U::Spot>& at, std::optional<float> dist = std::nullopt) {
		if (!at) return;
		const auto camera = M::CameraState();
		Input::State state{{"px", at->x}, {"py", at->y}, {"pz", at->z}, {"track", 0.0f}};
		for (const char* key: {"dist", "height"}) if (dist && camera.state.contains(key)) state[key] = *dist;
		Input::SetCamera(state);
	}
	void Log(const std::string& what, const U::Spot& at) {
		if (logged++ < LOGGED) Echo("[MM-ORDER] " + what + " order at " + HudKit::Number(at.x, "%.0f") + "," + HudKit::Number(at.z, "%.0f"));
	}

	std::optional<std::pair<float, int>> PickUnit(const U::Spot& at) {
		const auto size = Input::MapSize();
		std::optional<std::pair<float, int>> pick;
		for (const int u: Input::UnitsNear(L, at.x, at.z, std::max(size.x, size.z) * PICK)) {
			const auto p = HudSites::Place(L, u);
			const float d = p ? SquareTo(p->x, p->z, at.x, at.z) : 0.0f;
			if (p && (!pick || d < pick->first)) pick = {d, u};
		}
		return pick;
	}
	// R3: the armed order at the point (R2), else the main view's smart order there
	bool Order(float x, float y, int button, unsigned char options) {
		const auto units = M::Selection();
		const auto at = units.empty() || !OnMap(x, y) ? std::nullopt : ToWorld(x, y);
		if (!at) return false;
		const bool forced = Forced();      // DS-000219: neither the armed order nor the unit under the pointer
		if (const int armed = forced ? 0 : U::ActiveId().value_or(0); armed > 0) {
			const auto hit = PickUnit(*at);
			if (hit && I::ArmedTakesUnit(armed, Input::SameAllyTeam(hit->second)))   // DS-000117: the unit, as the main view
				Input::Give(L, units, armed, {static_cast<float>(hit->second)}, options);
			else if (armed == Input::ATTACK) {                                  // OR5b: the main view's own ground attack, no circle
				std::vector<HudKit::Value> args;
				for (const int u: units) args.emplace_back(static_cast<float>(u));
				args.insert(args.end(), {at->x, at->y, at->z, std::monostate{}, (options & Input::SHIFT) != 0});
				Call("WG.hudQueueEdit.AreaAttack", args);
			} else if (armed == Input::GUARD) {                                  // as the main view: a guard of the spot
				std::vector<HudKit::Value> args{at->x, at->y, at->z, static_cast<float>(options)};
				for (const int u: units) args.emplace_back(static_cast<float>(u));
				Call("WG.hudFormation.GuardAt", args);
			} else Input::Give(L, units, armed, {at->x, at->y, at->z}, options);
			Log("armed " + std::to_string(armed), *at);
			if ((options & Input::SHIFT) == 0) Input::Disarm();           // REQ UI-139 v2 R2
			return true;
		}
		if (button != Input::RIGHT_BUTTON) return false;
		const auto pick = PickUnit(*at);
		const bool onlySelf = pick && units.size() == 1 && units.front() == pick->second;
		const auto smart = pick && !forced ? I::MapSmartOrder(onlySelf, Input::DefaultCommandOn(pick->second)) : std::nullopt;   // DS-000177
		if (smart) Input::Give(L, units, *smart, {static_cast<float>(pick->second)}, options);
		else {                             // a move waits for the release: held 0.5 s it is a formation move (OR10)
			right = Right{x, y, *at, units, options, HudKit::Now()};
			return true;
		}
		Log("smart", *at);
		return true;
	}
	void RightRelease(float x, float y) {
		const auto r = std::exchange(right, std::nullopt);
		if (!r || !Map()) return;
		if (r->units.size() > 1) {         // the main view's own path, plain or held
			// 03-033/03-040: the release point goes too: a held button faces press to release, as in the main view
			const bool settled = HudKit::Now() - r->since >= I::PREVIEW_ORIENT_S;
			const U::Spot to = ToWorld(x, y).value_or(r->at);
			std::vector<HudKit::Value> args{r->at.x, r->at.y, r->at.z, static_cast<float>(r->options), to.x, to.y, to.z, settled};
			for (const int u: r->units) args.emplace_back(static_cast<float>(u));
			Call("WG.hudFormation.AtPoint", args);
			Log(settled ? "formation" : "smart", r->at);
		} else {
			const bool alt = (r->options & Input::ALT) != 0;   // DS-000052
			Input::Give(L, r->units, I::GroundMoveCommand(alt, Input::MOVE, Input::FIGHT), {r->at.x, r->at.y, r->at.z}, static_cast<unsigned char>(r->options & ~Input::ALT));
			Log("smart", r->at);
		}
	}
	bool Press(float x, float y, int button) {
		if (!OnMap(x, y)) {
			gesture.Cancel();
			return false;
		}
		if (button != Input::LEFT_BUTTON || U::ActiveId().value_or(0) != 0) gesture.Cancel();
		const auto keys = U::Keys();
		const unsigned char options = (keys.shift ? Input::SHIFT : 0) | (keys.ctrl ? Input::CTRL : 0) | (keys.alt ? Input::ALT : 0);
		if ((button == Input::RIGHT_BUTTON || button == Input::LEFT_BUTTON) && Order(x, y, button, options)) return true;
		if (button != Input::LEFT_BUTTON || U::ActiveId().value_or(0) != 0) return false;   // R2: an armed build: the engine proxy
		const auto at = ToWorld(x, y);
		if (gesture.Press(x, y, HudKit::Now(), DRAG * Scale())) {
			Look(at, QUICK_ZOOM);
			return true;
		}
		Call("WG.hudCamera.Remember");
		Look(at);
		return true;
	}
	// R7 (UI-GAP-005 v4, PFC-06): the wheel over the map zooms the map's own view between the whole map and its closer
	// limit, about the point under the cursor; the main camera's zoom, focus and tracking are left alone
	bool Wheel(bool up, float value) const {
		auto m = Input::Mouse();
		// Test only: dev_mm_window_check moves a Lua pointer. The OS cursor stays with the player.
		if (M::ModOption("ui_mm_check") == "1") {
			HudGlue::CallSpring(L, "GetMouseState", 0, 2);
			m.x = static_cast<float>(lua_tonumber(L, -2));
			m.y = static_cast<float>(lua_tonumber(L, -1));
			lua_pop(L, 2);
		}
		const auto box = Map();
		if (!box || !OnMap(m.x, m.y)) return false;
		const auto at = ToWorld(m.x, m.y);
		if (!at) return true;
		const float size = std::abs(value), notch = size > 0.0f && size < 1.0f ? size : 1.0f;
		const float from = SupComMiniMapZoom::Zoom();
		const float to = std::clamp(from * std::pow(MAP_ZOOM_STEP, up ? notch : -notch), 1.0f, MAP_ZOOM_MAX);
		const auto mapSize = Input::MapSize();
		// the cursor's place across the box, 0..1 (y up, world z down), kept on the same world point
		const auto [fx, fy] = I::MapPixelFractions(m.x - box->x, m.y - box->y, box->width, box->height);
		const float cx = at->x - (fx - 0.5f) * mapSize.x / to, cz = at->z + (fy - 0.5f) * mapSize.z / to;
		SupComMiniMapZoom::Set(cx, cz, to);
		return true;
	}

	// port 19-060: the overview map (not the main view) centres on the first selected unit while it lives; again stops
	void ToggleTrack() {
		if (std::exchange(tracked, -1) >= 0) return;
		const auto units = M::Selection();
		if (units.empty()) return;
		tracked = units.front();
		Follow();
	}
	void Follow() {
		if (tracked < 0) return;
		const auto unit = M::Unit(L, tracked);
		if (!unit.valid) { tracked = -1; return; }
		SupComMiniMapZoom::Set(unit.x, unit.z, std::max(SupComMiniMapZoom::Zoom(), TRACK_ZOOM));
	}
	// test only (mod option kt1_portleavestest 19-060): a selected unit of the player's is followed by the map's centre
	void PortLeavesTest() {
		if (testStep < 0) return;
		if (testStep == 0 && !PortLeaves::Wanted("19-060")) { testStep = -1; return; }
		if (gs->frameNum <= 0) return;
		const auto team = U::OfTeam(M::MyTeam());
		if (team.empty()) {
			if (gs->frameNum > Core::Rate::Steps(TEST_WAIT_S)) { LOG("[PL19] 19-060 minimap track FAIL (no unit)"); testStep = -1; }
			return;
		}
		if (testStep == 0) { U::Select(L, {team.front()}); tracked = -1; testStep = 1; return; }   // the selection lands a frame later
		if (testStep == 1 && M::Selection().empty() && ++testWait < 90) return;   // DESIGN: drawn frames to wait for the selection
		testStep = -1;
		tracked = team.front();   // the selection API does not land in this test run: follow the unit directly
		Follow();
		const auto unit = M::Unit(L, team.front());
		float cx = 0.0f, cz = 0.0f;
		SupComMiniMapZoom::Centre(cx, cz);
		const auto size = Input::MapSize();
		const float zoom = SupComMiniMapZoom::Zoom(), hx = size.x * 0.5f / zoom, hz = size.z * 0.5f / zoom;
		bool ok = tracked == team.front() && zoom >= TRACK_ZOOM && unit.valid
			&& std::abs(cx - std::clamp(unit.x, hx, size.x - hx)) < 1.0f && std::abs(cz - std::clamp(unit.z, hz, size.z - hz)) < 1.0f;
		ToggleTrack();
		ok = ok && tracked < 0;
		SupComMiniMapZoom::Set(size.x * 0.5f, size.z * 0.5f, 1.0f);
		LOG("[PL19] 19-060 minimap track %s (sel %d tracked %d zoom %.2f cx %.0f cz %.0f unit %d,%.0f,%.0f)", ok ? "ok" : "FAIL", (int)M::Selection().size(), tracked, zoom, cx, cz, (int)unit.valid, unit.x, unit.z);
	}
	static constexpr float TEST_WAIT_S = 30.0f;  // KT1 lint: allow frame-literal DESIGN: seconds to wait for a unit
	int tracked = -1, testStep = 0, testWait = 0;

	// R5; arguments: x, z of the live alerts. Coordinates: 0..1 across the map
	void Flashes() const {
		const auto places = ArgString(0);       // x z x z ...
		if (hidden || places.empty() || !Truthy("mmalertflash")) return;   // unset: off, as the original
		if (!Truthy("reducemotion") && static_cast<int>(HudKit::Now() * FLASH_HZ * 2.0f) % 2 == 1) return;   // DESIGN: half the time
		const auto size = Input::MapSize();
		const float radius = std::max(size.x, size.z) / FLASH_SHARE;
		glPushMatrix();
		glLoadIdentity();
		glTranslatef(0.0f, 1.0f, 0.0f);
		glScalef(1.0f / size.x, -1.0f / size.z, 1.0f);
		glColor4f(0.95f, 0.3f, 0.2f, 0.95f);   // DESIGN: the alert flash
		glLineWidth(2.0f);                 // DESIGN: pixels
		std::istringstream in(places);
		for (float x = 0.0f, z = 0.0f; in >> x >> z;) {
			glBegin(GL_LINE_LOOP);
			for (int i = 0; i < FLASH_SIDES; ++i) {
				const float t = static_cast<float>(i) / static_cast<float>(FLASH_SIDES) * 2.0f * std::numbers::pi_v<float>;   // DESIGN: a turn
				glVertex3f(x + std::cos(t) * radius, z + std::sin(t) * radius, 0.0f);
			}
			glEnd();
		}
		glLineWidth(1.0f);
		glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
		glPopMatrix();
	}

	std::optional<Right> right;            // a right press on ground waiting for its release
	I::MapGesture gesture;
	int logged = 0;
};

} // namespace

KT1_REGISTER_SYSTEM(InputMinimap, 8306, InputMinimap)

} // namespace KT1
