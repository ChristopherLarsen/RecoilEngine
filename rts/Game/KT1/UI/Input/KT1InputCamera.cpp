/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The UI side of our camera (code/LuaUI/Widgets/cam_kardashev.lua; CAM-001, CAM-002, docs/ui/camera.md; parity plan 2): the
// game's proportions and pacing sent to the engine's controller, the zoom, look, rotate, track, reset, pop and free-camera
// keys, the commander lock, the tracking label, the hold under the far plane and (design data) outside units. The numbers
// are gamedata/camera_values of the data set; InputGlue.cpp makes WG.cameraOptions.

#include "InputPanel.h"

#include "Game/KT1/Core/Input/CameraPan.h"
#include "Game/KT1/Host/HudActions.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/InputWorld.h"
#include "Game/KT1/KT1Register.h"
#include "Game/UI/KeyCodes.h"
#include "Game/KT1/Rules/Common/PortLeavesTest.h"
#include "Sim/Misc/GlobalSynced.h"
#include "System/Log/ILog.h"

namespace KT1 {
namespace {

namespace I = Core::Input;
namespace M = HudMatch;
namespace U = HudUnits;

constexpr char NAME[] = "InputCamera";
constexpr int DIED = 3, MOVED = 5;        // DESIGN: the controller's trackEnd codes
constexpr int LOCKED = 2;                 // DESIGN: its trackMode of the commander lock
constexpr float FULL = 1.00001f;          // DESIGN: over the hold
constexpr float KEEP_OUT = 0.9f, OUT_STEP = 1.1f, OUT_NEAR = 6.0f, OUT_AROUND = 200.0f;   // DESIGN (owner bug 2026-11-25)
constexpr int OUT_TRIES = 20;             // DESIGN
constexpr float SPREAD = 1.25f, WITHIN = 0.95f, ENOUGH = 1.29f;                 // DESIGN: the far plane's hold

struct Row { const char* id; const char* config; bool number; bool defaultOn = false; };
constexpr Row ROWS[] = {
	{"cam_rotate", "KardashevCamRotateSpeed", true}, {"cam_invert", "KardashevCamInvertPan", false},
	{"cam_edgepans", "KardashevCamEdgePan", false, true}, {"cam_arrowpan", "KardashevCamArrowPan", false, true},
	{"cam_panfast", "KardashevCamPanFastScale", true}, {"cam_edgespeed", "KardashevCamEdgeSpeed", true},
	{"replay_select", "KardashevReplaySelectScale", true}};

class InputCamera final: public InputPanel {
public:
	InputCamera(): InputPanel(PanelInfo(NAME, "LuaUI/input/input_camera.lua (cam_kardashev)")) {}

protected:
	bool Ready() const override { return M::CameraState().name == "kardashev"; }   // the stock camera runs untouched
	HudKit::Entry Doors() const override {
		if (SwitchMode() != Mode::On || !Ready()) return {};
		return {-40, {                    // DESIGN: the widget's layer
			{"lua", "camera", ""},
			{"start", "", "start"},
			{"step", "", ""},
			{"on", "options", "options"},
			{"callin", "SelectionChanged", "selected"},
			{"shutdown", "", "end"},
			{"action", "track", "command", {"=track", "=-1"}},
			{"action", "cam_reset", "command", {"=reset", "=1"}},
			{"action", "cam_pop", "pop"},
			{"action", "cam_look", "look", {"camLook.Key"}},
			{"action", "cam_north", "north"},
			{"action", "cam_zoomin", "key", {"=-1", "=0"}},
			{"action", "cam_zoomout", "key", {"=1", "=0"}},
			{"action", "cam_zoomin_fast", "key", {"=-1", "=1"}},
			{"action", "cam_zoomout_fast", "key", {"=1", "=1"}},
			{"action", "cam_turn_left", "spinkey", {"=-1"}},
			{"action", "cam_turn_right", "spinkey", {"=1"}},
			{"action", "cam_free", "free"},
			{"action", "lock_zoom", "lockzoom"},
			{"api", "stratZoom.K", "zoom", {"=k"}},
			{"api", "stratZoom.Dist", "zoom", {"=dist"}},
			{"api", "stratZoom.Fit", "zoom", {"=fit"}},
			{"api", "stratZoom.IconAlpha", "zoom", {"=alpha"}},
			{"api", "stratZoom.ElmosPerPixel", "zoom", {"=epp"}},
			{"api", "stratZoom.Near", "zoom", {"=dMin"}},
			{"api", "stratZoom.Far", "zoom", {"=dMax"}},
			{"api", "stratZoom.Busy", "busy"},
			{"api", "stratZoom.Held", "held"},
			{"api", "stratZoom.ZoomLocked", "zoomLocked"},
			{"api", "stratZoom.Wheel", "command", {"=wheel"}},
			{"api", "stratZoom.Tilt", "command", {"=tilt"}},
			{"api", "stratZoom.ReleasePitch", "command", {"=tiltHeld", "=0"}},
			{"api", "stratZoom.ZoomTo", "command", {"=zoomTo"}},
			{"api", "stratZoom.ZoomKey", "command", {"=zoomKey"}},
			{"api", "stratZoom.KeyZoom", "key"},
			{"api", "stratZoom.Pop", "pop"},
			{"api", "camLook.Begin", "forced"},
			{"api", "camLook.Release", "letgo"},
			{"api", "camLook.Active", "looking"},
			{"api", "camLook.Turn", "turn"},
			{"api", "camLook.FaceNorth", "north"},
			{"api", "camLook.Settling", "settling"},
			{"api", "camFollow.Toggle", "command", {"=track", "=-1"}},
			{"api", "camFollow.Start", "follow"},
			{"api", "camFollow.Stop", "command", {"=track", "=0"}},
			{"api", "camFollow.Cancel", "command", {"=track", "=0"}},
			{"api", "camFollow.Active", "following"},
			{"api", "camFollow.Mode", "mode"},
			{"api", "camFollow.Unit", "unit"},
			{"api", "camFollow.Last", "last"},
		}};
	}
	void Taken() override {
		Values();
		look.reset();
		spinKey.reset();
		glide.reset();
		zoomLocked = false;   // CAM-002 R8: lock_zoom is session-only, starts unlocked
		Steer({{"wheelLock", 0.0f}});
		label = "-";
	}
	void Released() override { label = "-"; }

	void Update(float dt) override {
		auto c = M::CameraState();
		Hold(c);
		if (pace.outOfUnits != 0.0f) OutOfUnits(c);   // C-11: off on parity data
		Playable();
		Look();
		SpinKeys(dt);
		PortLeavesTest();
		Label(c);
		if (const float g = Glide(1.0f); glide != g) {
			glide = g;
			Steer({{"glide", g}});
		}
	}
	int Event(const std::string& name) override {
		const auto c = M::CameraState();
		const auto number = [this](float v) {
			lua_pushnumber(L, v);
			return 1;
		};
		if (name == "zoom") return number(ZoomValue(c.state, ArgString(0)));
		if (name == "busy") return Answer(Field(c.state, "u") != Field(c.state, "uTarget"));
		if (name == "held") return Answer(Field(c.state, "tiltHeld") > 0.0f);
		if (name == "zoomLocked") return Answer(zoomLocked);
		if (name == "looking") return Answer(look.has_value());
		if (name == "settling") return Answer(Field(c.state, "reverting") > 0.0f);
		if (name == "following") return Answer(Field(c.state, "trackMode") > 0.0f);
		if (name == "mode" || name == "last") {
			const char* text = name == "mode" ? Mode(Field(c.state, "trackMode")) : Ended(Field(c.state, "trackEnd"));
			if (text == nullptr) return 0;
			lua_pushstring(L, text);
			return 1;
		}
		if (name == "unit") {
			const float u = Field(c.state, "trackUnit", -1.0f);
			return u >= 0.0f ? number(u) : 0;
		}
		if (name == "start") Start();
		else if (name == "options") Options();
		else if (name == "command") Steer({{ArgString(0), Text(1)}});
		else if (name == "key") KeyZoom(c, static_cast<int>(Text(0)), ArgBool(1) && Text(1) != 0.0f);
		else if (name == "pop") Pop(c);
		else if (name == "look") StartLook(ArgNil(0) ? 0 : static_cast<int>(ArgNumber(0)), false);
		else if (name == "forced") StartLook(0, true);
		else if (name == "letgo") {
			if (look) look->release = true;
		} else if (name == "turn") Input::SetCamera({{"turn", static_cast<float>(ArgNumber(0))}});
		else if (name == "spinkey") StartSpinKey(static_cast<int>(Text(0)));
		else if (name == "north") Input::SetCamera({{"revert", 1.0f}});
		else if (name == "free") ToggleFree();
		else if (name == "lockzoom") ToggleZoomLock();
		else if (name == "follow") Steer({{ArgString(1) == "commander" ? "commander" : "track", ArgNumber(0)}});
		else if (name == "selected") {
			if (Truthy("cam_lock")) Lock();
		} else if (name == "end" && !label.empty() && label != "-") ShowLabel("");
		return 0;
	}

private:
	struct Held { I::LookPin pin; int key = 0; bool forced = false, release = false; };
	struct Spin { int key = 0; float dir = 0; };
	struct Pace {                          // config/camera.lua
		float keySpin = 90.0f, keySpinFast = 2.0f;   // DESIGN: the rotate keys, degrees a second; the Ctrl factor
		float outOfUnits = 1.0f;                     // DESIGN (owner bug 2026-11-25): the zoom backs out of units; 0: off
	};

	float Text(int i) const {              // a number, or a door's "=text"
		const auto v = Arg(i);
		if (const auto* s = std::get_if<std::string>(&v)) return std::strtof(s->c_str(), nullptr);
		if (const auto* b = std::get_if<bool>(&v)) return *b ? 1.0f : 0.0f;
		return ArgNumber(i);
	}
	static const char* Mode(float mode) { return mode == 1.0f ? "follow" : mode == static_cast<float>(LOCKED) ? "commander" : nullptr; }
	static const char* Ended(float code) {
		switch (static_cast<int>(code)) {
			case 1: return "pan";
			case DIED: return "died";
			case 4: return "key";          // DESIGN: the controller's code
			case MOVED: return "moved";
			default: return nullptr;
		}
	}
	static float ZoomValue(const Input::State& s, const std::string& what) {
		const auto z = ZoomNow();
		if (what == "k") return z.farShare;
		if (what == "alpha") return z.iconAlpha;
		if (what == "epp") return z.elmosPerPixel;
		return Field(s, what == "fit" ? "dMax" : what.c_str());
	}

	// (name, value, ...) of CAM, FEEL and the widget's own numbers
	void Values() {
		const std::map<std::string, float*> own{{"fov_long_tan", &cam.fovLongTan}, {"limit_factor", &cam.limitFactor}, {"limit_margin", &cam.limitMargin},
			{"key_share", &cam.keyShare}, {"key_share_fast", &cam.keyShareFast}, {"KEY_SPIN", &pace.keySpin}, {"KEY_SPIN_FAST", &pace.keySpinFast},
			{"OUT_OF_UNITS", &pace.outOfUnits}};
		feel.clear();
		const auto* root = HudData::Table("gamedata/camera_values");
		if (root == nullptr) return;
		const auto number = [](const Data::Node& n) { return std::strtof(n.text.c_str(), nullptr); };
		const auto take = [&](const Data::Node& from) {
			for (size_t i = 0; i < from.keys.size(); ++i)
				if (const auto found = own.find(from.keys[i]); found != own.end()) *found->second = number(from.items[i]);
		};
		take(*root);
		if (const auto* limits = root->Find("CAM")) take(*limits);
		if (const auto* f = root->Find("FEEL")) for (size_t i = 0; i < f->keys.size(); ++i) feel[f->keys[i]] = number(f->items[i]);
	}
	// FEEL, with the furthest zoom's factor and margin of CAM (the controller fits the playable area itself, C-2) and, where
	// FEEL sets no fov, the constant one of fov_long_tan (horizontal, degrees)
	Input::State Feel() const {
		constexpr float HALF_TURN = 180.0f;   // DESIGN: degrees
		auto out = feel;
		out["limitFactor"] = cam.limitFactor;
		out["limitMargin"] = cam.limitMargin;
		const float fov = 2.0f * std::atan(cam.fovLongTan) * HALF_TURN / std::numbers::pi_v<float>;
		if (!out.contains("fovNear")) out["fovNear"] = fov;
		if (!out.contains("fovFar")) out["fovFar"] = fov;
		return out;
	}
	// MAP-001: the playable rectangle, where the game defines one; applied again whenever the game changes it
	void Playable() {
		Input::State play;
		for (const char* key: {"playX0", "playZ0", "playX1", "playZ1"}) {
			const auto v = M::GameParam(key);
			if (const auto* f = std::get_if<float>(&v)) play[key] = *f;
		}
		constexpr size_t ALL = 4;          // DESIGN: the rectangle's numbers
		if (play.size() != ALL || play == playable) return;
		playable = play;
		Steer(play);
	}
	Input::State playable;
	void Start() {
		Playable();
		// the engine's camera state holds 32 pairs and drops the rest (CCameraController::StateMap): the feel goes in parts
		constexpr size_t PART = 24;        // DESIGN: under the engine's 32, with room for a caller's own keys
		Input::State part;
		for (const auto& kv: Feel()) {
			part.insert(kv);
			if (part.size() == PART) { Steer(part); part.clear(); }
		}
		if (!part.empty()) Steer(part);
		zoomLocked = false;   // CAM-002 R8: lock_zoom is session-only, starts unlocked
		Steer({{"wheelLock", 0.0f}});
		LoadCameraOptions();
		Options();
		if (Truthy("cam_lock")) Lock();
	}
	// a pan channel's setting: explicit false is off, absent is on (19-007); a present non-boolean counts as on, like Truthy
	std::optional<bool> Channel(const char* id) const {
		const auto v = Profile(id);
		if (const auto* b = std::get_if<bool>(&v)) return *b;
		if (std::holds_alternative<std::monostate>(v)) return std::nullopt;
		return true;
	}
	// Gameplay stores slider values. The controller uses multiples of the
	// default. Read the same defaults and steps the dialog actually presents.
	struct Slider {
		const char* id;
		const char* legacy;
		float base = 0.0f;
	};
	Slider wheel{"cam_wheelsens", "cam_wheel"}, pan{"cam_panspeed", "cam_pan"}, pop{"cam_zoompop", "cam_pop"};
	void LoadCameraOptions() {
		const auto* table = HudData::Table("gamedata/hud_options");
		const auto* rows = table ? table->Find("rows") : nullptr;
		if (!rows) return;
		for (const auto& row: rows->items) {
			const auto* id = row.Find("id");
			const auto* def = row.Find("default");
			const auto* steps = row.Find("values");
			if (!id || !def || !steps || steps->items.empty()) continue;
			for (Slider* slider: {&wheel, &pan, &pop}) {
				if (id->text != slider->id) continue;
				slider->base = std::strtof(def->text.c_str(), nullptr);
				if (!std::holds_alternative<std::monostate>(Profile(slider->id))) continue;
				const float old = ProfileNumber(slider->legacy, 0.0f);
				if (old <= 0.0f) continue;
				// The old wheel id was shared by the absolute slider and the
				// multiplier row. Above the latter's maximum only the slider fits.
				const float target = I::LegacyCameraValue(old, slider->base, slider == &wheel);
				float nearest = std::strtof(steps->items.front().text.c_str(), nullptr);
				for (const auto& step: steps->items) {
					const float value = std::strtof(step.text.c_str(), nullptr);
					if (std::abs(target - value) < std::abs(target - nearest)) nearest = value;
				}
				SetProfile(slider->id, nearest);
			}
		}
		for (const auto& [id, old]: {std::pair{"cam_invert", "cam_invertpan"}, std::pair{"cam_edgepans", "cam_edgepan"}}) {
			if (Channel(id).has_value()) continue;
			if (const auto v = Channel(old)) SetProfile(id, *v);
		}
	}
	float Scale(const Slider& slider) const {
		if (slider.base <= 0.0f) return ProfileNumber(slider.legacy, 1.0f);
		return ProfileNumber(slider.id, slider.base) / slider.base;
	}
	void Options() {
		Input::SetFloat("KardashevCamWheelSensitivity", Scale(wheel));
		Input::SetFloat("KardashevCamPanSpeed", Scale(pan));
		for (const auto& row: ROWS) {
			if (row.number) Input::SetFloat(row.config, ProfileNumber(row.id, 1.0f));
			else if (row.defaultOn) Input::SetInt(row.config, I::PanChannelOn(Channel(row.id)) ? 1 : 0);
			else Input::SetInt(row.config, Truthy(row.id) ? 1 : 0);
		}
		Steer({{"freeRotate", Truthy("cam_free") ? 1.0f : 0.0f}});
	}
	void ToggleFree() {                    // Ctrl+V, kept in the profile like the options' row
		const bool on = !Truthy("cam_free");
		SetProfile("cam_free", on);
		Call("WG.hud.SaveProfile");
		Options();
		if (!on) Input::SetCamera({{"revert", 1.0f}});   // C-7: the view turns back once the free camera is off
		Echo(on ? "Free camera on: turns are kept, the view may leave the map" : "Free camera off: north up");
	}
	void ToggleZoomLock() {                // CAM-002 R8: lock_zoom, this session only (no profile row)
		zoomLocked = !zoomLocked;
		Steer({{"wheelLock", zoomLocked ? 1.0f : 0.0f}});
		Echo(zoomLocked ? "Zoom locked: wheel zoom off, zoom keys still work" : "Zoom unlocked: wheel zoom back on");
	}
	void Lock() {
		for (const int u: M::Selection()) {
			const auto* d = U::TeamOf(u) == M::MyTeam() && !Input::Dead(u) ? U::Of(L, u) : nullptr;
			if (d != nullptr && d->CommandUnit()) return Steer({{"commander", static_cast<float>(u)}});
		}
	}

	// C-2, CAM-002 R3: a share of the zoom range (width) a press, gliding; zooming in follows the pointer (C-6)
	void KeyZoom(const M::Camera& c, int dir, bool fast) {
		const float least = Field(c.state, "zoomMin"), most = Field(c.state, "zoomMax");
		if (least > 0.0f) Steer({{"zoomAt", I::KeyZoom(cam, least, most, Field(c.state, "uTarget", Field(c.state, "u")), dir, fast)}});
	}
	// C-8: from far out the close view at the pointer, from closer in the whole map; at once (the controller's own)
	void Pop(const M::Camera&) {
		Input::SetCamera({{"pop", Scale(pop)}}, 0.0f);
	}

	// C-7: the look key, held: the mouse turns and tilts the view (the controller allows it below its gate zoom or in the
	// free camera); let go, the view turns back unless the free camera keeps it (TurnsBack)
	void StartLook(int key, bool forced) {
		if (look) return;
		const auto m = Input::Mouse();
		look = Held{{static_cast<float>(m.x), static_cast<float>(m.y)}, key, forced, false};
	}
	void Look() {
		if (look && !look->release && (look->forced || Input::KeyDown(look->key))) {
			const auto m = Input::Mouse();
			const bool warp = look->pin.Move(m.x, m.y, Field(M::CameraState().state, "spinAllowed", 1.0f) != 0.0f);
			if (look->pin.Moved()) Input::SetCamera({{"spinX", look->pin.dx}, {"spinY", look->pin.dy}});   // over the gate the camera lets a turn go
			if (warp) Input::Warp(look->pin.x, look->pin.y);
		} else if (look) {
			look.reset();
			Input::State end{{"look", 0.0f}};
			if (TurnsBack(false)) end["revert"] = 1.0f;
			Input::SetCamera(end);
		}
	}
	bool TurnsBack(bool rotateKey) const { return I::TurnsBack(Truthy("cam_northup"), Truthy("cam_free"), rotateKey); }
	// C-7: the rotate keys turn the view while held, at any zoom, and the turn is kept unless cam_northup is on (Ctrl: faster)
	static int KeyCodeOf(const char* id, bool held = false) {
		for (const auto& spec: HudActions::Map().Keys(id)) {
			const auto plus = spec.rfind('+');
			const int code = keyCodes.GetCode(plus == std::string::npos ? spec : spec.substr(plus + 1));
			if (code > 0 && (!held || Input::KeyDown(code))) return code;
		}
		return 0;
	}
	// test only (mod option kt1_portleavestest 19-012): both keyboard turn actions have a key that reaches a key code
	void PortLeavesTest() {
		if (testDone || gs->frameNum <= 0) return;
		testDone = true;
		if (!PortLeaves::Wanted("19-012")) return;
		const bool ok = KeyCodeOf("cam_turn_left") > 0 && KeyCodeOf("cam_turn_right") > 0;
		LOG("[PL19] 19-012 rotate keys %s", ok ? "ok" : "FAIL");
	}
	bool testDone = false;
	void StartSpinKey(int dir) {
		const int key = KeyCodeOf(dir < 0 ? "cam_turn_left" : "cam_turn_right", true);
		if (key > 0) spinKey = Spin{key, static_cast<float>(dir)};
	}
	void SpinKeys(float dt) {
		if (!spinKey) return;
		if (!Input::KeyDown(spinKey->key)) {
			spinKey.reset();
			if (TurnsBack(true)) Input::SetCamera({{"revert", 1.0f}});
			return;
		}
		const auto keys = U::Keys();
		if (keys.alt) return;
		// The two settings are stored relative to the tuned speeds. With
		// the lowest Ctrl setting a press should never slow the camera.
		const float rate = I::KeyboardTurnRate(pace.keySpin, pace.keySpinFast, ProfileNumber("cam_keyspin", 1.0f),
			ProfileNumber("cam_keyspinfast", 1.0f), keys.ctrl);
		Input::SetCamera({{"turn", spinKey->dir * rate * dt}});
	}

	void ShowLabel(const std::string& text) {
		if (text == label) return;
		label = text;
		if (!text.empty()) HudKit::Text("tracking", text);
		Show("tracking", !text.empty());
		HudKit::Class("hud", "is-tracking", !text.empty());
	}
	void Label(const M::Camera& c) {
		const auto* mode = Mode(Field(c.state, "trackMode"));
		ShowLabel(mode == nullptr ? "" : std::string(mode) == "commander" ? "Tracking: Commander" : "Tracking");
	}
	// RND-005 v2 R15: never past a far plane that would clip the ground (the controller keeps the zoom inside its range;
	// C-11: its far plane reaches past the furthest view, so this holds nothing there). A turned view may pass the range
	void Hold(M::Camera& c) const {
		const float plane = Input::FarPlane(), fit = Field(c.state, "dMax");
		if (plane <= 0.0f || fit <= 0.0f || plane >= fit * ENOUGH || Field(c.state, "rotated") > 0.0f) return;
		const float most = std::min(fit, WITHIN * plane / SPREAD);
		if (Field(c.state, "dist") <= most * FULL) return;
		Input::SetCamera({{"dist", most}});
		c = M::CameraState();
	}
	bool Inside(const M::Camera& c, float d) const {
		const auto at = [&](const char* focus, const char* dir) { return Field(c.state, focus) - Field(c.state, dir) * d; };
		const float x = at("px", "dx"), y = at("py", "dy"), z = at("pz", "dz");
		for (const int u: Input::UnitsNear(L, x, z, OUT_AROUND)) {
			const auto s = Input::SphereOf(L, u);
			if (!s) continue;
			const float dx = x - s->at.x, dy = y - s->at.y, dz = z - s->at.z, r = s->radius * KEEP_OUT;
			if (dx * dx + dy * dy + dz * dz < r * r) return true;
		}
		return false;
	}
	void OutOfUnits(const M::Camera& c) const {
		float d = Field(c.state, "dist");
		if (!c.state.contains("dx") || !c.state.contains("dMin") || d > Field(c.state, "dMin") * OUT_NEAR || !Inside(c, d)) return;
		for (int i = 0; i < OUT_TRIES; ++i) {
			d *= OUT_STEP;
			if (!Inside(c, d)) break;
		}
		Input::SetCamera({{"zoomTo", d}});
	}

	I::CamValues cam;
	Pace pace;
	Input::State feel;
	std::optional<Held> look;
	std::optional<Spin> spinKey;           // the rotate key held
	std::optional<float> glide;
	bool zoomLocked = false;               // CAM-002 R8: lock_zoom, this session only
	std::string label = "-";
};

} // namespace

KT1_REGISTER_SYSTEM(InputCamera, 8308, InputCamera)

} // namespace KT1
