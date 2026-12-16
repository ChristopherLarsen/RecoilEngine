/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "Game/KT1/Core/Registry/Switch.h"
#include "Game/KT1/UI/HudHost/HudProfile.h"
#include "FrontLoading.h"

#include "FrontData.h"
#include "FrontLaunch.h"
#include "LaunchPaint.h"

#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/KT1Registry.h"
#include "System/FileSystem/FileHandler.h"
#include "System/Log/ILog.h"

#include <RmlUi/Core.h>

#include "Game/GameSetup.h"
#include "Game/GlobalUnsynced.h"
#include "Rendering/Fonts/glFont.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/Textures/NamedTextures.h"
#include "System/Config/ConfigHandler.h"
#include "System/FileSystem/FileSystem.h"
#include "System/SupComSplash.h"
#include <SDL_keycode.h>
#include <ctime>

CONFIG(bool, KT1ConnectionDiagnostics).defaultValue(false).description("Display the stock pregame connection and checksum details.");

namespace KT1::FrontLoading {
namespace {

namespace B = Front::Boxes;
namespace M = HudMatch;
using Front::Facts;
using HudData::T;
std::string lastTip;

constexpr const char* DRAWN_FILE = "launch-drawn.txt";   // tools/launch/play.ps1 waits for it
constexpr const char* FACES[] = {"fonts/rajdhani/Rajdhani-Regular.ttf", "fonts/rajdhani/Rajdhani-Medium.ttf", "fonts/rajdhani/Rajdhani-SemiBold.ttf",
	"fonts/barlowsemicondensed/BarlowSemiCondensed-Regular.ttf", "fonts/barlowsemicondensed/BarlowSemiCondensed-Medium.ttf"};

class Screen {
public:
	Screen(): start(HudKit::Now()), shell(M::ModOption("frontend") == "1") {
		scale = B::UiScale(Facts::Read(HudProfile::File(), SPRING_VFS_RAW).value_or(""));
		hideTips = HudProfile::Flag("hidetips");
		LOG("[LOAD] tips %s", hideTips ? "hidden" : "shown");
		stamp = T("main.stamp", {{"1", Facts::GameVersion()}});
		build = Facts::BuildLine();
		map = M::MapName();
		if (!shell) FindMap();
	}
	B::Progress progress;

	void Draw() {
		paint.Begin(1.0f);
		paint.Ground();
		paint.Title();
		if (shell) Shell();
		else Match();
		if (!hideTips) {
			const int index = static_cast<int>((HudKit::Now() - start) / B::TIP_SECONDS);
			if (index != previousTip) {
				previousTip = index;
				lastTip = Front::Launch::Tip(index);
			}
			paint.Tip(lastTip);
		}
		paint.Credit();
		paint.End();
		pending = true;
	}

	void Presented() {
		if (!pending || marked) return;
		marked = true;
		LOG("[LOAD-DRAWN] loading screen presented");
		Front::Launch::WriteFile(DRAWN_FILE, std::to_string(std::clock()));
	}

private:
	static std::string Doing(const B::Row& row) {
		for (int i = 0; i < B::READY; ++i) if (row[i].state == B::State::Active) return T("boot.doing", {{"1", T(row[i].label)}});
		return T("loading.starting");
	}
	void Shell() {
		const auto row = B::States(B::BOOT, progress.Step(), false, false);
		paint.Row(row);
		paint.Line(Doing(row), paint.theme.live);
	}
	void Match() {
		paint.Map(title);
		std::string missing;
		bool others = false;
		const auto cards = Roster(missing, others);
		std::string notice;
		if (progress.Finished() && others) notice = missing.empty() ? T("loading.waiting_finish") : T("loading.waiting_connect", {{"1", missing}});
		const auto row = B::States(B::MATCH, progress.Step(), progress.Finished(), progress.Finished() && notice.empty());
		paint.Row(row);
		paint.Line(notice.empty() ? Doing(row) : notice, notice.empty() ? paint.theme.live : paint.theme.warn);
		paint.Cards(cards, scale);
		paint.Stamp(stamp, build);
	}
	// what the engine shows of the others while loading is only whether their connection is up
	std::vector<Front::LaunchPaint::Card> Roster(std::string& missing, bool& others) const {
		std::vector<Front::LaunchPaint::Card> out;
		const auto& theme = paint.theme;
		for (const auto& army: M::Armies()) {
			if (army.gaia) continue;
			Front::LaunchPaint::Card card;
			const auto player = army.ai ? std::nullopt : M::Player(army.leader);
			const auto number = std::to_string(army.team);
			card.team = {Share(army.rgb[0]), Share(army.rgb[1]), Share(army.rgb[2]), 1.0f};   // DESIGN: the colour's parts
			card.me = player && army.leader == M::MyPlayer();
			if (army.ai) card.name = T("loading.computer", {{"1", number}});
			else card.name = player && !player->name.empty() ? player->name : T("loading.player", {{"1", number}});
			if (!player) card.state = T("loading.ready"), card.stateInk = theme.ok;
			else if (card.me && progress.Finished()) card.state = T("loading.loaded"), card.stateInk = theme.ok;
			else if (card.me) card.state = T("loading.loading_pct", {{"1", std::to_string(progress.Percent())}}), card.stateInk = theme.live;
			else if (!player->active) card.state = T("loading.connecting"), card.stateInk = theme.warn;
			else if (progress.Finished()) card.state = T("loading.loading"), card.stateInk = theme.live;
			else card.state = T("loading.connected"), card.stateInk = theme.inkDim;
			if (player && !card.me) {
				others = true;
				if (!player->active) missing += (missing.empty() ? "" : ", ") + card.name;
			}
			out.push_back(std::move(card));
		}
		return out;
	}
	static float Share(unsigned part) { return static_cast<float>(part) / 255.0f; }   // DESIGN: byte range

	void FindMap() {
		title = Core::Front::ShortName(map);
		const auto maps = Facts::Packaged();
		const Core::Front::Map* entry = nullptr;
		for (const auto& m: maps) if (entry == nullptr && (m.name == map || m.title == map)) entry = &m;
		if (entry != nullptr && !entry->title.empty()) title = entry->title;
		if (M::ModOption("t08_catalog_probe") != "1" || map.empty()) return;
		std::string found = "fallback";
		if (entry != nullptr) found = "entry=\"" + entry->name + "\" preview=\"" + entry->preview + "\" starts=" + std::to_string(entry->starts.size());
		LOG("[MAP-CATALOG] LuaIntro archive maps=%d %s map=\"%s\"", static_cast<int>(maps.size()), found.c_str(), map.c_str());
	}
	Front::LaunchPaint paint;
	float start, scale = 1.0f;
	bool shell, hideTips = false;
	std::string stamp, build, map, title;
	int previousTip = -1;
	bool marked = false, pending = false;
};

Screen* screen = nullptr;                   // not freed at exit: its faces need the window's GL context

unsigned cover = 0;
std::string menuScript, splash;
const char* failure = nullptr;
bool notified = false;

bool PlayerView() {
	return !SupComSplash::ShowProgressText() && !configHandler->GetBool("KT1ConnectionDiagnostics");
}

void ReleaseCover() {
	if (cover) glDeleteTextures(1, &cover);
	cover = 0;
	if (!splash.empty()) CNamedTextures::Free(splash);
	splash.clear();
	notified = false;
}
} // namespace

// Only the SDL window survives an in-process reload. Keep a single copy of
// the finished cover through VFS teardown, then free it on the GL thread.
bool KeepCover() {
	if (!PlayerView()) return false;
	ReleaseCover();
	const auto w = globalRendering->viewSizeX, h = globalRendering->viewSizeY;
	if (w <= 0 || h <= 0) return false;
	glPushAttrib(GL_TEXTURE_BIT);
	glActiveTexture(GL_TEXTURE0);
	glGenTextures(1, &cover);
	glBindTexture(GL_TEXTURE_2D, cover);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, globalRendering->viewPosX, globalRendering->viewPosY, w, h, 0);
	GLint width = 0;
	glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &width);
	glPopAttrib();
	if (width != w) ReleaseCover();
	LOG("[KT1 launch] retained cover %d x %d", width, h);
	return cover != 0;
}

void JoinReturn(std::string script) { menuScript = std::move(script); }
bool Failed() { return failure != nullptr; }

bool JoinFailed(bool timeout) {
	if (!PlayerView() || menuScript.empty()) return false;
	failure = timeout ? "Connection timed out" : "Unable to join this match";
	LOG_L(L_WARNING, "[KT1 launch] %s", failure);
	return true;
}

bool ConnectionKey(int key) {
	if (!PlayerView() || menuScript.empty()) return false;
	if (key != SDLK_ESCAPE && !(failure && (key == SDLK_RETURN || key == SDLK_KP_ENTER))) return false;
	failure = nullptr;
	gameSetup->reloadScript = std::move(menuScript);
	menuScript.clear();
	gu->globalReload = true;
	return true;
}

bool Connection(bool local, bool connected, int seconds) {
	if (!PlayerView()) return false;
	if (!notified) {
		notified = true;
		if (!cover) {
			const auto path = FileSystem::EnsurePathSepAtEnd(configHandler->GetString("SplashScreenDir")) + "splash.png";
			if (CFileHandler::FileExists(path, SPRING_VFS_RAW)) splash = path;
		}
		LOG("[KT1 launch] %s pregame, retained=%d splash=%d", local ? "local" : "remote", int(cover != 0), int(!splash.empty()));
	}
	Front::LaunchPaint paint(false);
	paint.Begin(1);
	paint.Backdrop(cover, splash);
	paint.End();
	if (!local || (cover == 0 && splash.empty())) {
		font->Begin();
		font->SetTextColor(0.75f, 0.9f, 0.94f, 1.0f);
		constexpr int flags = FONT_CENTER | FONT_SCALE | FONT_NORM;
		const char* label = local ? "Starting game" : connected ? "Waiting for host" : "Connecting";
		if (failure) font->glPrint(0.5f, 0.29f, 1.4f, flags, failure);
		else font->glFormat(0.5f, 0.29f, 1.4f, flags, "%s   %ds", label, seconds);
		const char* action = menuScript.empty() ? "Shift + Esc to quit" : failure ? "Enter to return to menu" : "Esc to cancel";
		font->glPrint(0.5f, 0.24f, 1.0f, flags, action);
		font->End();
	}
	return true;
}

void Presented() { if (screen) screen->Presented(); }

const std::string& LastTip() { return lastTip; }

bool Start() {
	ReleaseCover();
	menuScript.clear();
	failure = nullptr;
	Stop();
	lastTip.clear();
	if (Registry::Runs("FrontLaunch")) screen = new Screen;
	return screen != nullptr;
}
bool On() { return screen != nullptr; }
void Message(const std::string& text) { if (screen != nullptr) screen->progress.Message(text); }
void Draw() { if (screen != nullptr) screen->Draw(); }
void Stop() {
	delete screen;
	screen = nullptr;
}
void Faces() {
	if (!Registry::Runs("FrontLaunch")) return;
	for (const char* file: FACES) {
		if (CFileHandler::FileExists(file, SPRING_VFS_RAW_FIRST)) Rml::LoadFontFace(file, false);
		else LOG_L(L_ERROR, "[KT1 front] theme font missing: %s", file);
	}
}

} // namespace KT1::FrontLoading
