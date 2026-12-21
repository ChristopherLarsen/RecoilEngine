/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudCapture, the clip recorder (docs/tools/CLIP-RECORDER.md) and the screenshot key and button.
// A clip is every drawn frame of some seconds of game time at full window size, clips/<time>/f00001.bmp ... and clip.json in the
// write folder. Only the game's own picture is read, after everything on it is drawn; the REC mark is drawn after the read.
// Harness: mod options clip_at=<game frame>, clip_seconds=<n>, clip_fps=<n> (the game slows down for n frames a game second),
// clip_quit=1 (quit when written). A quit another widget sends meanwhile waits for the clip.
//
// Replaces:   code/LuaUI/Widgets/hud_capture.lua
// Switch:     mod option kt1_hudcapture. Unsynced
// Reads:      the frame on screen, the game clock
// Writes:     clips/ in the write folder; the sim speed while a harness clip runs
// Lua:        WG.hudCapture { Start, Stop, Active, Count, Dir, Shots, ShotClick, RowHiddenAtShot }

#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudScene.h"
#include "Game/KT1/KT1Register.h"
#include "System/FileSystem/DataDirsAccess.h"
#include "System/FileSystem/FileQueryFlags.h"
#include "Game/KT1/Core/Common/Utf8File.h"
#include "System/Log/ILog.h"
#include "lib/lua/include/LuaInclude.h"

#include <cmath>
#include <cstdlib>
#include <ctime>
#include <fstream>

namespace KT1 {
namespace {

namespace M = HudMatch;
namespace S = HudScene;
using Core::HudKit::Fmt;

constexpr char NAME[] = "HudCapture";
constexpr float SECONDS = 5.0f;           // REQ owner 2026-11-14: a clip's length in game seconds
constexpr float SLOWEST = 0.02f;          // DESIGN (dev tool): sim speed while recording
constexpr float FIRST_SPEED = 0.05f;      // DESIGN (dev tool)
constexpr float SPEED_STEP = 0.15f;       // DESIGN (dev tool): a smaller change of speed is not sent
constexpr float LEAST = 0.001f;           // DESIGN: seconds, no division by nothing
constexpr int SHOT_TAKE = 5, SHOT_SHOW = 9;   // PLACEHOLDER: frames after the button's click

float Option(const char* key, float def) {
	const auto v = M::ModOption(key);
	char* end = nullptr;
	const float f = std::strtof(v.c_str(), &end);
	return end == v.c_str() ? def : f;
}
float GameSeconds() { return M::Seconds(); }

class HudCapture final: public HudKit::Panel {
public:
	HudCapture(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_capture.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		HudKit::Entry out{900, {   // DESIGN: the widget's layer
			{"action", "capture_frames", "start"}, {"action", "screenshot", "shot"},
			{"api", "hudCapture.Start", "start"}, {"api", "hudCapture.Stop", "stop"}, {"api", "hudCapture.Active", "active"},
			{"api", "hudCapture.Count", "count"}, {"api", "hudCapture.Dir", "dir"}, {"api", "hudCapture.Shots", "shots"},
			{"api", "hudCapture.ShotClick", "click"}, {"api", "hudCapture.RowHiddenAtShot", "rowhidden"},
			{"callin", "ViewResize", "stop"}, {"callin", "DrawScreenPost", "post"},
			{"shutdown", "", "stop"},
		}};
		if (Option("clip_at", -1.0f) >= 0.0f) out.doors.push_back({"lua", "capturequit"});
		return out;
	}
	void Attach() override { OnClick("sc-shot", [this] { Click(); }); }
	// counted here, not while drawing: a screenshot command given while LuaUI draws leaves the HUD out of the picture
	void Update(float) override {
		if (active) ++drawn;
		const float at = Option("clip_at", -1.0f);
		if (at >= 0.0f && !autoDone && !active && static_cast<float>(M::Frame()) >= at) {
			autoDone = true;
			Start(std::nullopt);
		}
		if (shot < 0) return;
		if (++shot == SHOT_TAKE) {
			rowHidden = rowOff;
			Call("WG.actions.Run", {std::string("screenshot")});
		} else if (shot >= SHOT_SHOW) {
			Row("visible");
			rowOff = false;
			shot = -1;
		}
	}
	int Event(const std::string& name) override {
		if (name == "post") Post();
		else if (name == "start") Start(ArgNil(0) ? std::nullopt : std::optional<float>(ArgNumber(0)));
		else if (name == "stop") {
			if (active) Stop();
		} else if (name == "shot") Shot();
		else if (name == "click") Click();
		else return Reply(name);
		return 0;
	}

private:
	int Reply(const std::string& name) {
		if (name == "active") lua_pushboolean(L, active);
		else if (name == "count") lua_pushnumber(L, static_cast<float>(count));
		else if (name == "shots") lua_pushnumber(L, static_cast<float>(shots));
		else if (name == "rowhidden") lua_pushboolean(L, rowHidden);
		else if (name == "dir" && !folder.empty()) lua_pushstring(L, folder.c_str());
		else if (name == "quit") {            // a quit command: true, it waits
			if (active) {
				quitHeld = true;
				LOG("[CLIP] quit held until the clip is written");
			}
			lua_pushboolean(L, active);
		} else return 0;
		return 1;
	}

	// game time covered; wall time while paused or before the game starts
	float Covered() const {
		if (M::Paused() || GameSeconds() <= 0.0f) return HudKit::Now() - wall;
		return GameSeconds() - game;
	}
	void Start(std::optional<float> seconds) {
		if (active) return;
		view = HudKit::ViewSize();
		const std::time_t now = std::time(nullptr);
		char stamp[32] = {};                  // DESIGN: room for the time
		std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", std::localtime(&now));
		folder = std::string("clips/") + stamp;
		S::MakeFolder(folder);
		active = true;
		count = drawn = 0;
		length = seconds.value_or(Option("clip_seconds", SECONDS));
		game = GameSeconds();
		wall = HudKit::Now();
		last.reset();
		rate = Option("clip_fps", 0.0f);
		if (rate > 0.0f) {
			Command("setminspeed " + HudKit::Number(SLOWEST, "%.2f"));
			Command("setspeed " + HudKit::Number(speed = FIRST_SPEED, "%.2f"));
		}
		LOG("[CLIP] start %s", folder.c_str());
	}
	void Stop() {
		active = false;
		if (rate > 0.0f) Command("setspeed 1");
		const float covered = std::max(Covered(), LEAST), fps = static_cast<float>(count) / covered;
		const int w = static_cast<int>(view.width), h = static_cast<int>(view.height);
		std::ofstream out;
		const std::string clipPath = dataDirsAccess.LocateFile(folder + "/clip.json", FileQueryFlags::WRITE);
		if (!::KT1::Core::Utf8File::OpenWrite(out, clipPath)) LOG_L(L_ERROR, "[CLIP] cannot write %s", clipPath.c_str());
		else out << Fmt(R"({"frames": %d, "width": %d, "height": %d, "seconds": %.4f, "fps": %.4f, "game_frame_end": %d, "flipped": false, "slowed": %s})",
			count, w, h, covered, fps, M::Frame(), rate > 0.0f ? "true" : "false") << "\n";
		LOG("[CLIP] done frames=%d drawn=%d seconds=%.2f fps=%.2f %dx%d %s", count, drawn, covered, fps, w, h, folder.c_str());
		Call("WG.hudAlerts.Raise", {std::string("capture"), std::string("built"), Fmt("Clip recorded: %d frames", count)});
		if (M::ModOption("clip_quit") != "1" && !quitHeld) return;
		LOG("[M0] autotest finished, quitting");
		Command("quitforce");
	}
	void Shot() {
		Command("screenshot png");
		++shots;
		Call("WG.hudAlerts.Raise", {std::string("screenshot"), std::string("screenshot"), std::string("Screenshot copied")});
	}
	// the button: the row is hidden (nothing moves) while the picture is taken
	static bool Row(const char* visibility) {
		auto* row = HudKit::El("session");
		if (row != nullptr) row->SetProperty("visibility", visibility);
		return row != nullptr;
	}
	void Click() {
		if (shot >= 0) return;
		rowOff = Row("hidden");
		if (rowOff) shot = 0;
		else Call("WG.actions.Run", {std::string("screenshot")});
	}
	void Pace() {                             // about the wanted frames a game second
		const float now = HudKit::Now();
		if (last) {
			const float want = std::clamp(1.0f / std::max(now - *last, LEAST) / rate, SLOWEST, 1.0f);
			if (std::fabs(want - speed) / speed > SPEED_STEP) Command("setspeed " + HudKit::Number(speed = want, "%.3f"));
		}
		last = now;
	}
	void Post() {
		if (!active) return;
		++count;
		if (rate > 0.0f) Pace();
		S::SavePicture(static_cast<int>(view.width), static_cast<int>(view.height), folder + Fmt("/f%05d.bmp", count));
		if (Covered() >= length) return Stop();
		constexpr float DESIGN_HEIGHT = 1080.0f, RIGHT = 70.0f, UP = 40.0f, PAD = 6.0f, WIDE = 56.0f, HIGH = 18.0f, DOT = 12.0f;   // DESIGN: the REC mark
		const float s = std::max(1.0f, view.height / DESIGN_HEIGHT), x = view.width - RIGHT * s, y = UP * s;
		const float top = view.height - y;
		HudDraw::Rect({0.0f, 0.0f, 0.0f, 0.55f}, {x - PAD * s, top - PAD * s, x + WIDE * s, top + HIGH * s});   // DESIGN
		HudDraw::Rect({0.95f, 0.15f, 0.12f, 1.0f}, {x, top, x + DOT * s, top + DOT * s});                      // DESIGN
		HudDraw::Text("REC", x + HIGH * s, top, DOT * s, {1.0f, 1.0f, 1.0f, 1.0f});
		HudDraw::End();
	}

	bool active = false, autoDone = false, quitHeld = false, rowOff = false, rowHidden = false;
	int count = 0, drawn = 0, shots = 0;
	int shot = -1;                            // frames since the button's click
	float length = 0.0f, game = 0.0f, wall = 0.0f, rate = 0.0f, speed = 1.0f;
	std::optional<float> last;
	HudKit::Size view{0.0f, 0.0f};
	std::string folder;
};

} // namespace

KT1_REGISTER_SYSTEM(HudCapture, 8098, HudCapture)

} // namespace KT1
