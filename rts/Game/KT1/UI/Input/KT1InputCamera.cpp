/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The UI side of our camera (code/LuaUI/Widgets/cam_kardashev.lua; CAM-001, CAM-002, docs/ui/camera.md): the game's proportions and
// pacing sent to the engine's controller, the zoom, look, track, reset, pop and free-camera keys, the commander lock, the tracking
// label, the turn back to north, the hold at the furthest view and outside units. The numbers are gamedata/camera_values of
// the data set; InputGlue.cpp makes WG.cameraOptions.

#include "InputPanel.h"

#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/InputWorld.h"
#include "Game/KT1/KT1Register.h"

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
constexpr float NOTCH = 4.0f;             // DESIGN: degrees a tilt notch
constexpr float TURNED = 1e-3f;           // DESIGN: radians
constexpr float SPREAD = 1.25f, WITHIN = 0.95f, ENOUGH = 1.29f;                 // DESIGN: the far plane's hold

struct Row { const char* id; const char* config; bool number; };
constexpr Row ROWS[] = {{"cam_wheel", "KardashevCamWheelSensitivity", true}, {"cam_pan", "KardashevCamPanSpeed", true},
	{"cam_rotate", "KardashevCamRotateSpeed", true}, {"cam_invertpan", "KardashevCamInvertPan", false}};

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
			{"action", "cam_free", "free"},
			{"api", "stratZoom.K", "zoom", {"=k"}},
			{"api", "stratZoom.Dist", "zoom", {"=dist"}},
			{"api", "stratZoom.Fit", "zoom", {"=fit"}},
			{"api", "stratZoom.IconAlpha", "zoom", {"=alpha"}},
			{"api", "stratZoom.ElmosPerPixel", "zoom", {"=epp"}},
			{"api", "stratZoom.Near", "zoom", {"=dMin"}},
			{"api", "stratZoom.Far", "zoom", {"=dMax"}},
			{"api", "stratZoom.Busy", "busy"},
			{"api", "stratZoom.Held", "held"},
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
		turn.reset();
		before.reset();
		shape = {};
		glide.reset();
		label = "-";
	}
	void Released() override { label = "-"; }

	void Update(float dt) override {
		auto c = M::CameraState();
		const auto view = HudKit::ViewSize();
		if (view.width != shape.width || view.height != shape.height) {
			shape = view;
			Steer(Feel());                 // the fov follows the view's shape (CAM-001 R1)
			c = M::CameraState();
		}
		Hold(c);
		OutOfUnits(c);
		TurnBack(c);
		Look(c, dt);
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
		if (name == "looking") return Answer(look.has_value());
		if (name == "settling") return Answer(turn.has_value());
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
		else if (name == "look") StartLook(c, ArgNil(0) ? 0 : static_cast<int>(ArgNumber(0)), false);
		else if (name == "forced") StartLook(c, 0, true);
		else if (name == "letgo") {
			if (look) look->release = true;
		} else if (name == "turn") {
			if (look && turn) *turn += ArgNumber(0);
		} else if (name == "north") FaceNorth(c);
		else if (name == "free") ToggleFree();
		else if (name == "follow") Steer({{ArgString(1) == "commander" ? "commander" : "track", ArgNumber(0)}});
		else if (name == "selected") {
			if (Truthy("cam_lock")) Lock();
		} else if (name == "end" && !label.empty() && label != "-") ShowLabel("");
		return 0;
	}

private:
	struct Held { float x = 0, y = 0; int key = 0; float rx = 0, tilt = 0; bool forced = false, release = false; };
	struct Pace {                          // config/camera.lua
		float popDist = 80.0f, popSplit = 0.5f, popGlide = 0.3f, lookTurn = 1.0f, lookTilt = 90.0f, lookBack = 0.4f, turnEase = 0.035f, northBack = 0.5f;   // DESIGN (2026-10-30)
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
			{"key_share", &cam.keyShare}, {"key_share_fast", &cam.keyShareFast}, {"POP_DIST", &pace.popDist}, {"POP_SPLIT", &pace.popSplit},
			{"POP_GLIDE", &pace.popGlide}, {"LOOK_TURN", &pace.lookTurn}, {"LOOK_TILT", &pace.lookTilt}, {"LOOK_BACK", &pace.lookBack},
			{"TURN_EASE", &pace.turnEase}, {"NORTH_BACK", &pace.northBack}};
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
	I::CamLimits Limits() const {
		const auto view = HudKit::ViewSize();
		const auto map = Input::MapSize();
		return I::LimitsOf(cam, view.width, view.height, map.x, map.z);
	}
	Input::State Feel() const {
		const auto l = Limits();
		auto out = feel;
		out["fovNear"] = out["fovFar"] = l.fov;
		out["margin"] = l.margin;
		out["dMax"] = l.dMax;
		return out;
	}
	void Start() {
		Input::State play;                 // the playable rectangle, where the game defines one
		for (const char* key: {"playX0", "playZ0", "playX1", "playZ1"}) {
			const auto v = M::GameParam(key);
			if (const auto* f = std::get_if<float>(&v)) play[key] = *f;
		}
		constexpr size_t ALL = 4;          // DESIGN: the rectangle's numbers
		if (play.size() == ALL) Steer(play);
		Steer(Feel());
		Steer({{"clearL", 0.0f}, {"clearR", 0.0f}, {"clearT", 0.0f}, {"clearB", 0.0f}});   // CAM-001 R5: nothing is kept clear
		Options();
		if (Truthy("cam_lock")) Lock();
	}
	void Options() {
		for (const auto& row: ROWS) {
			if (row.number) Input::SetFloat(row.config, ProfileNumber(row.id, 1.0f));
			else Input::SetInt(row.config, Truthy(row.id) ? 1 : 0);
		}
		Steer({{"freeRotate", Truthy("cam_free") ? 1.0f : 0.0f}});
	}
	void ToggleFree() {                    // Ctrl+V, kept in the profile like the options' row
		const bool on = !Truthy("cam_free");
		SetProfile("cam_free", on);
		Call("WG.hud.SaveProfile");
		Options();
		Echo(on ? "Free camera on: Alt+middle-drag turns, Ctrl+wheel tilts" : "Free camera off: north up");
	}
	void Lock() {
		for (const int u: M::Selection()) {
			const auto* d = U::TeamOf(u) == M::MyTeam() && !Input::Dead(u) ? U::Of(L, u) : nullptr;
			if (d != nullptr && d->CommandUnit()) return Steer({{"commander", static_cast<float>(u)}});
		}
	}

	void KeyZoom(const M::Camera& c, int dir, bool fast) {
		const float least = Field(c.state, "dMin"), most = Field(c.state, "dMax");
		if (least > 0.0f) Steer({{"zoomTo", I::KeyZoom(cam, least, most, Field(c.state, "uTarget", Field(c.state, "u")), dir, fast)}});
	}
	// from high up the close view at the pointer, from low down the whole map (the controller's own)
	void Pop(const M::Camera& c) {
		if (Field(c.state, "u") <= pace.popSplit) return Steer({{"pop", 1.0f}});
		const auto m = Input::Mouse();
		const auto at = Input::GroundAt(m.x, m.y);
		if (!at) return;
		const float d = std::clamp(pace.popDist * ProfileNumber("cam_pop", 1.0f), Field(c.state, "dMin"), std::max(Field(c.state, "dMin"), Field(c.state, "dMax", INFINITY)));
		Input::SetCamera({{"px", at->x}, {"pz", at->z}, {"dist", d}, {"track", 0.0f}}, Glide(pace.popGlide));
	}

	// the look key, held: the mouse turns and tilts; the heading follows eased and is kept, the tilt goes back
	void StartLook(const M::Camera& c, int key, bool forced) {
		if (look) return;
		const auto m = Input::Mouse();
		look = Held{m.x, m.y, key, Field(c.state, "rx"), Field(c.state, "tiltHeld"), forced, false};
		turn = turn.value_or(Field(c.state, "ry"));
	}
	void FaceNorth(const M::Camera& c) {
		turn.reset();
		const float ry = Field(c.state, "ry");
		Input::SetCamera({{"ry", ry + I::WrapAngle(-ry)}}, Glide(pace.northBack));
	}
	void Look(const M::Camera& c, float dt) {
		if (look && !look->release && (look->forced || Input::KeyDown(look->key))) {
			const auto m = Input::Mouse();
			const float dx = m.x - look->x, dy = m.y - look->y;
			if (dx != 0.0f || dy != 0.0f) {
				const auto view = HudKit::ViewSize();
				*turn += dx / std::max(1.0f, view.width) * 2.0f * std::numbers::pi_v<float> * pace.lookTurn;   // DESIGN: radians of a turn
				if (dy != 0.0f) Input::SetCamera({{"tilt", dy / std::max(1.0f, view.height) * pace.lookTilt / NOTCH}});
				Input::Warp(look->x, look->y);
			}
		} else if (look) {
			const auto l = *std::exchange(look, std::nullopt);
			Input::State back{{"tiltHeld", 0.0f}};
			if (Truthy("cam_free") && l.tilt > 0.0f) back = {{"rx", l.rx}, {"tiltHeld", 1.0f}};
			Input::SetCamera(back, Glide(pace.lookBack));
			if (Truthy("cam_northup")) return FaceNorth(c);
		}
		if (!turn) return;
		const float ry = Field(c.state, "ry");
		if (*turn != ry) Input::SetCamera({{"ry", I::EaseTurn(ry, *turn, dt, pace.turnEase)}});
		else if (!look) turn.reset();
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
	// ending tracking keeps the heading; with "Return to north up" it eases to north, not after a scripted move
	void TurnBack(const M::Camera& c) {
		const float ry = Field(c.state, "ry");
		if (Field(c.state, "trackMode") > 0.0f) before = before.value_or(ry);
		else if (std::exchange(before, std::nullopt) && Truthy("cam_northup") && static_cast<int>(Field(c.state, "trackEnd")) != MOVED && std::abs(I::WrapAngle(ry)) > TURNED) FaceNorth(c);
	}

	// CAM-001 R5, RND-005 v2 R15: never past zoom_max, nor past a far plane that would clip the ground
	void Hold(M::Camera& c) const {
		float most = Limits().dMax;
		const float plane = Input::FarPlane(), fit = Field(c.state, "dMax");
		if (plane > 0.0f && (fit <= 0.0f || plane < fit * ENOUGH)) most = std::min(most, WITHIN * plane / SPREAD);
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
	std::optional<float> turn;             // the heading being eased to
	std::optional<float> before;           // the heading when tracking started
	std::optional<float> glide;
	HudKit::Size shape{};
	std::string label = "-";
};

} // namespace

KT1_REGISTER_SYSTEM(InputCamera, 8308, InputCamera)

} // namespace KT1
