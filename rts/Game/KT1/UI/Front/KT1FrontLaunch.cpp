/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: FrontLaunch (version 1, LUA-FREE FRONT). The launch screen: the loading screen (FrontLoading.cpp), the
// cover before a restart or a quit, the cover over a match's first frames, the wait for the other players, the fade into play,
// the theme's faces.
//
// Replaces:   code/LuaIntro/main.lua, LuaUI/frontend/loading/*.lua, widgets/fe_{cover,start_cover,fade,fonts,quit}.lua
// Switch:     mod option kt1_frontlaunch = 0 (default) / 1; family front (kt1_fam_front). Unsynced.
// Lua:        Spring.KT1.FrontLaunch.On: the Lua stands down
// Doc:        game-build docs/engine/rules/front.md
// Everything is drawn at the end of the frame, over the documents. The files in the write folder are shared with
// tools/launch/play.ps1, whose own identical backdrop takes the window over while the engine reloads.

#include "FrontLaunch.h"
#include "FrontLoading.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/UI/HudHost/HudProfile.h"
#include "LaunchPaint.h"

#include "Game/GameSetup.h"
#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Core/Front/Catalog.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudDraw.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/KT1Register.h"
#include "Game/Players/Player.h"
#include "Game/Players/PlayerHandler.h"
#include "Rendering/GlobalRendering.h"
#include "Rml/Backends/RmlUi_Backend.h"
#include "System/FileSystem/DataDirsAccess.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/FileQueryFlags.h"
#include "Game/KT1/Core/Common/Utf8File.h"
#include "System/Log/ILog.h"
#include "lib/lua/include/LuaInclude.h"

#include <ctime>
#include <functional>
#include <utility>

namespace KT1 {
namespace {

namespace M = HudMatch;
using HudData::T;

constexpr char NAME[] = "FrontLaunch";
constexpr const char *F_LAUNCHER = "launch-backdrop.txt", *F_COVER = "launch-cover.txt", *F_ACK = "launch-ack.txt";

struct CoverTimes {                         // seconds
	static constexpr float FADE = 0.35f;    // DESIGN: to the backdrop, when no document is up
	static constexpr float HOLD = 0.2f;     // DESIGN: at full cover after the mark, when no launcher runs
	static constexpr float ACK = 3.0f;      // DESIGN: the launcher's backdrop answers within this
	static constexpr float NO_FRAME = 1.0f; // nothing is drawn (a minimised window)
	static constexpr int FULL = 2;          // DESIGN: frames shown before the mark
};
struct StartTimes {
	static constexpr int DRAWN = 3;         // DESIGN: frames under cover: the first world draw and the one after it
	static constexpr int FRAME = 20;        // DESIGN: the game frame of 30 a second the cover holds to
	static constexpr float MOST = 3.0f;     // DESIGN: seconds: never longer (a paused or slow start)
	static constexpr float FADE = 0.25f;    // DESIGN: seconds
};
constexpr float FADE_HOLD = 0.15f, FADE = 0.9f;         // DESIGN: seconds at full cover, then the fade into play
constexpr float QUIT_NO_FRAME = 0.5f;                   // DESIGN: seconds
constexpr int QUIT_FRAMES = 3;                          // DESIGN: the card has reached the display
constexpr float CARD_SHARE = 30.0f, CARD_LEAST = 18.0f; // DESIGN: the card's text, a share of the window, px   // KT1 lint: allow frame-literal a share of the window's height

struct Cover {
	std::string kind, text, tip;
	std::function<void()> fn;
	float start = 0.0f, marked = -1.0f;
	bool instant = false, done = false, launcher = false;
	int full = 0;
	std::string seq;
};

std::string ReadFile(const char* name) {
	CFileHandler in(name, SPRING_VFS_RAW);
	std::string text;
	if (in.FileExists()) in.LoadStringData(text);
	return text;
}

class FrontLaunch;
FrontLaunch* running = nullptr;

class FrontLaunch final: public Rule, public DrawSystem {
public:
	FrontLaunch(): Rule({NAME, 1, false, "LuaUI/frontend/widgets/fe_cover.lua", false}) {}
	~FrontLaunch() override { if (running == this) running = nullptr; }

	void Start() override {
		if (SwitchMode() != Mode::On) return;
		running = this;
		fading = M::ModOption("fe_nofade") != "1";
		starting = M::ModOption("frontend") != "1" && M::ModOption("start_cover") != "0" && M::Frame() <= Core::Rate::Of30(StartTimes::FRAME);
		if (starting) mapName = Core::Front::ShortName(M::MapName());
		DrawPhases::Add(this);
	}
	void PushLua(lua_State* L) override {
		lua_pushboolean(L, SwitchMode() == Mode::On);
		lua_setfield(L, -2, "On");              // DESIGN: the table under the value
	}

	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return PhaseBit(DrawPhase::Update) | PhaseBit(DrawPhase::FrameEnd); }
	int Order() const override { return 9900; }   // DESIGN: over everything
	bool Active() const override { return Enabled() && SwitchMode() == Mode::On; }
	void Kill() override { paint.reset(); }
	void Draw(const DrawContext& ctx) override {
		if (ctx.phase == DrawPhase::Update) Update();
		else Frame();
	}

	bool Begin(const std::string& kind, const std::string& text, std::function<void()> fn) {
		if (cover) return false;
		cover = std::make_unique<Cover>();
		cover->kind = kind;
		cover->text = text;
		if (HudProfile::LoadingTips()) cover->tip = Front::Launch::Tip(0);
		cover->fn = std::move(fn);
		cover->start = HudKit::Now();
		// with a document up the backdrop is at full cover from its first frame; with none it fades in
		if (auto* context = RmlGui::GetContext("hud")) {
			for (const char* id: {"fe-body", "ig-body"}) {
				if (auto* document = context->GetDocument(id)) {
					document->Hide();
					cover->instant = true;
				}
			}
		}
		LOG("[FE-COVER] %s fading", kind.c_str());
		return true;
	}
	// The loading screen ends when this machine has loaded and the start cover holds three seconds at most; after them the
	// original shows one small dialog over the world until everybody is in, with no player list (gamemain.lua:521-535).
	void Wait() {
		const auto* own = playerHandler.IsValidPlayer(M::MyPlayer()) ? playerHandler.Player(M::MyPlayer()) : nullptr;
		if (own == nullptr || !own->active) return;   // the frame before the server's first messages: everybody still counts as missing
		for (int i = 0; i < playerHandler.ActivePlayers() && !waiting; ++i) {
			const auto* p = playerHandler.Player(i);
			if (i == M::MyPlayer() || p->IsFromDemo()) continue;
			waiting = !p->active || (!p->spectator && !p->IsReadyToStart());
		}
	}
	void Quit() {
		if (quitting >= 0) return;
		quitting = 0;
		quitAsked = HudKit::Now();
		LOG("[FE-QUIT] requested");
		quitCovered = Begin("quit", T("app.quitting"), [this] { End("backdrop shown"); });
	}

private:
	void End(const char* why) {
		if (sent) return;
		sent = true;
		LOG("[FE-QUIT] %s, quitting", why);
		gu->globalQuit = true;
	}
	void Update() {
		const float now = HudKit::Now();
		if (fading) {
			if (fadeStart < 0.0f) fadeStart = now;       // the first frame comes when loading is over
			if (now - fadeStart > FADE_HOLD + FADE) fading = false;
		}
		if (quitting >= 0 && !quitCovered && now - quitAsked > QUIT_NO_FRAME) End("no frame drawn");
		if (!cover || cover->done) return;
		const float t = now - cover->start;
		bool go = false;
		if (cover->marked < 0.0f) go = t > CoverTimes::FADE + CoverTimes::HOLD + CoverTimes::NO_FRAME && !cover->full;
		else if (cover->launcher) go = ReadFile(F_ACK).starts_with(cover->seq) || t >= cover->marked + CoverTimes::ACK;
		else go = t >= cover->marked + CoverTimes::HOLD;
		if (go) Run();
	}
	void Run() {
		cover->done = true;
		if (cover->marked < 0.0f) LOG("[FE-COVER] %s covered: %s", cover->kind.c_str(), cover->text.c_str());
		LOG("[FE-COVER] %s go", cover->kind.c_str());
		cover->fn();
	}

	void Frame() {
		if (!ready) {
			ready = true;
			LOG("[FE-READY] first frame drawn");
		}
		const bool wait = std::exchange(waiting, false);   // asked anew each frame, so it ends with the asking
		if (!fading && !starting && !cover && quitting < 0 && !wait) return;
		if (!paint) paint = std::make_unique<Front::LaunchPaint>();
		if (wait) DrawWait();
		if (fading) DrawFade();
		if (quitting >= 0 && !quitCovered) DrawCard();
		if (cover) DrawCover();
		if (starting) DrawStart();
	}
	void DrawWait() {
		if (!waitSaid) LOG("[START-WAIT] waiting for the other players");
		waitSaid = true;
		paint->Begin(1.0f);
		paint->Notice(T("loading.waiting_finish"));
		paint->End();
	}
	void DrawFade() {
		const float t = fadeStart < 0.0f ? 0.0f : HudKit::Now() - fadeStart;
		const float a = std::clamp(1.0f - (t - FADE_HOLD) / FADE, 0.0f, 1.0f);
		if (a <= 0.0f) return;
		paint->Begin(a);
		paint->Ground();
		paint->End();
	}
	void DrawCard() {
		const auto view = HudKit::ViewSize();
		const float size = std::max(CARD_LEAST, std::floor(view.height / CARD_SHARE));
		paint->Begin(1.0f);
		paint->Dim({0.02f, 0.035f, 0.05f, 0.92f});   // DESIGN: the ground, dark enough to read on
		HudDraw::Text(T("app.quitting"), view.width / 2.0f, view.height / 2.0f, size, {1.0f, 1.0f, 1.0f, 1.0f}, HudDraw::Align::Middle);   // DESIGN: the middle
		paint->End();
		if (++quitting >= QUIT_FRAMES) End("card shown");
	}
	void DrawCover() {
		auto& c = *cover;
		const float t = HudKit::Now() - c.start, a = c.instant ? 1.0f : std::min(1.0f, t / CoverTimes::FADE);
		Front::Boxes::Row row;
		paint->Begin(a);
		paint->Ground();
		paint->Title();
		paint->Line(c.text, paint->theme.live);
		if (Front::Boxes::ForKind(c.kind, row)) {
			paint->Row(row);
			paint->Tip(c.tip);
			paint->Credit();
		}
		paint->End();
		if (a < 1.0f || c.marked >= 0.0f || ++c.full < CoverTimes::FULL) return;
		c.marked = t;
		LOG("[FE-COVER] %s covered: %s", c.kind.c_str(), c.text.c_str());
		if (c.kind != "quit" && FrontLoading::KeepCover()) return;
		c.launcher = c.kind != "quit" && CFileHandler::FileExists(F_LAUNCHER, SPRING_VFS_RAW);
		if (!c.launcher) return;
		c.seq = std::to_string(std::time(nullptr)) + "-" + std::to_string(globalRendering->drawFrame);
		Front::Launch::WriteFile(F_COVER, c.seq + "|" + c.kind + "|" + c.text);
	}
	// the loading screen's last state, held over the first world draws, then faded out
	void DrawStart() {
		const float now = HudKit::Now();
		if (startAt < 0.0f) {
			startAt = now;
			Say("up", 0.0f);
		}
		const float held = now - startAt;
		++startDrawn;
		if (startFade < 0.0f && ((startDrawn > StartTimes::DRAWN && M::Frame() >= Core::Rate::Of30(StartTimes::FRAME)) || held >= StartTimes::MOST)) {
			startFade = held;
			Say("fading", held);
		}
		const float a = startFade < 0.0f ? 1.0f : 1.0f - (held - startFade) / StartTimes::FADE;
		if (a <= 0.0f) {
			starting = false;
			return Say("off", held);
		}
		paint->Begin(a);
		paint->Ground();
		paint->Title();
		paint->Map(mapName);
		paint->Row(Front::Boxes::Fixed(Front::Boxes::MATCH, Front::Boxes::READY));
		paint->Tip(FrontLoading::LastTip());
		paint->Credit();
		paint->Line(T("loading.starting"), paint->theme.live);
		paint->End();
	}
	static void Say(const char* what, float wall) { LOG("[START-COVER] %s game_f=%d wall_s=%.2f", what, M::Frame(), wall); }

	std::unique_ptr<Front::LaunchPaint> paint;
	std::unique_ptr<Cover> cover;
	bool ready = false, fading = false, starting = false, quitCovered = false, sent = false, waiting = false, waitSaid = false;
	float fadeStart = -1.0f, startAt = -1.0f, startFade = -1.0f, quitAsked = 0.0f;
	int quitting = -1, startDrawn = 0;
	std::string mapName;
};

} // namespace

namespace Front::Launch {

bool Restart(const std::string& kind, const std::string& text, const std::string& script) {
	if (running == nullptr) return false;
	const auto go = [script] {
		gameSetup->reloadScript = script;
		gu->globalReload = true;
	};
	if (!running->Begin(kind, text, go)) go();      // already covered by another: at once
	return true;
}
bool Quit() {
	if (running == nullptr) return false;
	running->Quit();
	return true;
}
bool Waiting() {
	if (running == nullptr) return false;
	running->Wait();
	return true;
}
std::string Tip(int i) {
	const int n = std::atoi(T("tip.count").c_str());
	if (n <= 0) return {};
	const auto number = std::to_string(i % n + 1);
	return T("tip." + std::string(number.size() > 1 ? "" : "0") + number);
}
void WriteFile(const char* name, const std::string& text) {
	const std::string path = dataDirsAccess.LocateFile(name, FileQueryFlags::WRITE);
	if (!::KT1::Core::Utf8File::WriteAll(path, text)) LOG_L(L_ERROR, "[KT1 front] cannot write %s", path.c_str());
}

} // namespace Front::Launch

KT1_REGISTER_SYSTEM(FrontLaunch, 8202, FrontLaunch)

} // namespace KT1
