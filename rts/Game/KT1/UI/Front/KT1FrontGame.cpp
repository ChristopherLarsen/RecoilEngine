/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface panel: FrontGame (version 1, LUA-FREE FRONT). The session screens inside a match: the game menu, saves and
// replays, the options over the match, the end of the game with its banner and the score screen.
//
// Replaces:   LuaUI/frontend/widgets/fe_ingame.lua, with screens/options.lua and stats.lua, lib/dialogs.lua, hudparts.lua
// Switch:     mod option kt1_frontgame = 0 (default) / 1; family front (kt1_fam_front). Unsynced; not in the front end itself.
// Lua:        the doors of a HUD panel (Host/HudKit.h); LuaUI/frontend/lib/front_glue.lua has what only Lua can do
// Doc:        game-build docs/engine/rules/front.md

#include "FrontLua.h"
#include "FrontPanel.h"
#include "FrontScreens.h"
#include "GameMenu.h"
#include "Game/GlobalUnsynced.h"

#include "Game/KT1/Core/Front/Saves.h"
#include "Game/KT1/Core/HudHost/HudLook.h"
#include "Game/KT1/Host/HudActions.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/UI/HudHost/HudStore.h"
#include "Rendering/GlobalRendering.h"
#include "Sim/Misc/TeamHandler.h"
#include "System/FileSystem/FileHandler.h"
#include "System/Input/KeyInput.h"
#include "System/Log/ILog.h"
#include "lib/lua/include/LuaInclude.h"

#include <SDL_keycode.h>

#include <algorithm>

namespace KT1 {
namespace {

namespace M = HudMatch;
using Front::Place;
using Front::Value;
constexpr char NAME[] = "FrontGame";
constexpr const char* DOCUMENT = "LuaUI/frontend/ingame.rml";
class FrontGame final: public Front::FrontPanel {
public:
	FrontGame(): FrontPanel(PanelInfo(NAME, "LuaUI/frontend/widgets/fe_ingame.lua")) {}
	~FrontGame() override { Close(); }

protected:
	HudKit::Entry Doors() const override {
		if (SwitchMode() != Mode::On || M::ModOption("frontend") == "1" || M::ModOption("setup_menu") == "1") return {};
		return {-1100, {   // DESIGN: the widget's layer
			{"step", "", "", {"hudSession.MenuOpen", "actions"}},
			{"on", "modalopen", "modalopen"},
			{"callin", "GameOver", "over"},
			{"callin", "KeyPress", "key", {"hudModal.Top", "textFocus", "keyMods.shift"}},
			{"api", "feGame.OpenMenu", "openmenu"},
			{"api", "feGame.ChatCommand", "chatcommand"},
			{"api", "feGame.Go", "go"},
			{"api", "feGame.Back", "back"},
			{"api", "feGame.SaveDialog", "savedialog"},
			{"api", "feGame.CloseDialog", "closedialog"},
			{"api", "feGame.GameOverTest", "over"},
			{"api", "feGame.RestartReplay", "restartreplay"},
			{"api", "feGame.ReplayLength", "replaylength"},
			{"lua", "frontgame"},
		}};
	}
	// a match was opened from the front end with its world switched off
	void Attach() override {
		globalRendering->drawGround = globalRendering->drawWater = globalRendering->drawSky = true;
		Close();
		if (!Open(DOCUMENT, {"ig-body", "ig-full", "ig-dialog", "ig-modal", "ig-toast"})) return Close();
		host->overlay = true;
		host->profile = ReadProfile();
		// the menu, its pages and the score take the look the match was opened with (bulkhead.rcss)
		host->Class("ig-body", "bulkhead", Core::HudHost::LookOf(host->Recall(Core::HudHost::LOOK_KEY).Text()) == Core::HudHost::Look::Bulkhead);
		menu = std::make_unique<Front::GameMenu>(*host);
		menu->full = [this](bool on) { Full(on); };
		hooked = false;
		playing = -1;
	}
	void Released() override { Close(); }

	void Update(float dt) override {
		if (!menu) return;
		if (!hooked && !ArgNil(0) && ArgBool(1)) {
			hooked = true;
			Call("WG.frontDo.Hook");
			host->Echo("session screens ready");
		}
		menu->Update(dt);
		WatchDefeat();
		if (ArgBool(0)) {
			Call("WG.hudSession.SetMenu", {false});
			OpenMenu();
		}
		if (menu->Ended()) HudKit::Class("gameover", "hidden", true);   // the banner replaces the HUD's panel
		Drain();
	}
	int Event(const std::string& name) override {
		if (!menu) return 0;
		if (name == "modalopen") {
			host->CloseMenu();              // no queued actions, no simulated Escape
			return 0;
		}
		Drain();                           // a click this frame comes before what is asked now
		const int results = Handle(name);
		Drain();
		return results;
	}

private:
	int Handle(const std::string& name) {
		if (name == "key") {
			lua_pushboolean(L, Key());
			return 1;
		}
		if (name == "state") return State(ArgString(0));
		if (name == "call") return Access(menu->Find(ArgString(0)));
		if (name == "restartreplay") {
			lua_pushboolean(L, menu->files.RestartReplay(static_cast<int>(ArgNumber(0, -1.0f)), ArgBool(1)));
			return 1;
		}
		if (name == "replaylength") return ReplayLength();
		if (name == "over") Over();
		else if (name == "openmenu") OpenMenu();
		else if (name == "chatcommand") menu->ChatCommand(ArgString(0), ArgString(1));
		else if (name == "menuaction") MenuAction();
		else if (name == "matchinfo") menu->ToggleInfo();
		else if (name == "go") menu->Go(ArgString(0));
		else if (name == "back") menu->Back();
		else if (name == "savedialog") menu->files.SaveDialog({});
		else if (name == "closedialog") host->Close();
		else if (name == "quicksave") QuickSave();
		else if (name == "quickload") QuickLoad();
		else if (name == "blur") host->BlurText();
		return 0;
	}
	bool Shift() const { return ArgBool(Place::SHIFT) || KeyInput::GetKeyModState(KMOD_SHIFT); }
	bool Key() {
		if ((!host->DialogOpen() && !menu->Page()) || !ArgNil(Place::TOP) || !ArgNil(Place::FIELD)) return false;
		if (ArgBool(Place::REPEAT)) return true;
		if (menu->InfoOpen() && InfoKey(static_cast<int>(ArgNumber(Place::KEY)), static_cast<int>(ArgNumber(Place::SCAN)))) {
			menu->ToggleInfo();        // an open dialog keeps every key from the actions: its own key closes it here
			return true;
		}
		return menu->Key(static_cast<int>(ArgNumber(Place::KEY)), Shift());
	}
	static bool InfoKey(int key, int scan) {
		const Core::HudActions::Mods mods{KeyInput::GetKeyModState(KMOD_CTRL) != 0, KeyInput::GetKeyModState(KMOD_SHIFT) != 0, KeyInput::GetKeyModState(KMOD_ALT) != 0};
		const auto ids = HudActions::Map().Pressed(key, mods, scan);
		return std::find(ids.begin(), ids.end(), "matchinfo") != ids.end();
	}
	int State(const std::string& key) {
		if (key == "dialog") lua_pushboolean(L, host->DialogOpen());
		else if (key == "curName" && menu->Page()) lua_pushstring(L, menu->PageName().c_str());
		else if (key == "toastT") lua_pushnumber(L, host->ToastLeft());
		else lua_pushnil(L);
		return 1;
	}
	// the length of the recording being watched, for the replay bar; nothing: not known
	int ReplayLength() {
		const auto file = M::LocalReplay();
		const auto info = file.empty() ? std::nullopt : Front::ReadDemo(file);
		if (!info || info->length <= 0 || (!info->map.empty() && info->map != M::MapName())) return 0;
		LOG("[REPLAYBAR] length %d s from %s", info->length, file.c_str());
		lua_pushnumber(L, info->length);
		return 1;
	}
	void Over() {
		std::vector<int> winners;
		for (int i = 0; !ArgNil(i); ++i) winners.push_back(static_cast<int>(ArgNumber(i)));
		const int army = gu->myPlayingTeam;
		menu->Over(winners, gu->myPlayingAllyTeam, teamHandler.IsValidTeam(army) && teamHandler.Team(army)->isDead);
	}
	// the army I played is gone and I have been made a spectator: say so once
	void WatchDefeat() {
		if (!gu->spectating) playing = M::OwnTeam();
		else if (playing >= 0 && teamHandler.IsValidTeam(playing) && teamHandler.Team(playing)->isDead) {
			playing = -1;
			if (!M::Replay()) menu->Out();
		}
	}
	void OpenMenu() {
		// FrontGlue owns F10 once the full menu is available. Match the session button's drop-down rules.
		if (host->DialogOpen() || menu->Page() || HudCore::BlocksGameMenu(L)) return;
		Call("WG.hudSession.Reveal", {false});
		Call("WG.hudRelations.Close");
		Call("WG.hudTools.SetOpen", {false});
		host->profile = ReadProfile();
		menu->Open(static_cast<int>(M::Float(M::TeamParam(L, M::OwnTeam(), "mch_recall_vote"), 0.0f)));
	}
	void MenuAction() {
		if (!host->DialogCancels()) return OpenMenu();
		if (!HudCore::BlocksGameMenu(L, host->TextFocused())) host->DialogKey(Front::Key::ESC);
	}
	static constexpr float TOLD_S = 3.0f;   // DESIGN: seconds
	void QuickSave() {
		if (menu->CanSave()) menu->files.Save(Core::Front::QUICK_SAVE);
		else host->Toast("The match cannot be saved now.", TOLD_S);
	}
	void QuickLoad() {
		const auto file = std::string("Saves/") + Core::Front::QUICK_SAVE + ".ssf";
		if (!menu->CanLoad()) host->Toast("This command requires a single-player match.", TOLD_S);
		else if (!CFileHandler::FileExists(file, SPRING_VFS_RAW)) host->Toast("There is no quick save yet.", TOLD_S);
		else menu->files.Load(file);
	}

	// the HUD goes under a page and comes back as it was
	void Full(bool on) {
		if (on == wasHidden.has_value()) return;
		if (on) {
			wasHidden = hidden;
			parts.clear();
			for (const char* id: Front::HUD_PARTS) {
				auto* e = HudKit::El(id);
				if (e == nullptr) continue;
				parts.emplace_back(id, e->IsClassSet("hidden"));   // before the HUD hides itself
				e->SetProperty("display", "none");
				e->SetClass("hidden", true);
			}
		} else {
			for (const auto& [id, hid]: parts) {
				auto* e = HudKit::El(id);
				if (e == nullptr) continue;
				e->SetClass("hidden", hid);
				e->RemoveProperty("display");
			}
			host->Echo("HUD parts put back");
		}
		Call("WG.hud.SetHidden", {on ? true : *wasHidden});   // last: the HUD's own show and hide rules have the final word
		if (!on) wasHidden.reset();
	}

	bool Own(const Front::Ask& ask) override {
		const auto arg = ask.args.empty() ? Value() : ask.args[0];
		if (ask.what == "menu") OpenMenu();
		else if (ask.what == "go") menu->Go(arg.Str());
		else if (ask.what == "back") menu->Back();
		else if (ask.what == "outside") {
			LoadOutside();
			menu->OutsideRead();
		} else if (ask.what == "rules") RulesMsg(arg.Str());
		else if (ask.what == "shot") Call("WG.hudCapture.ShotClick");   // once the menu is off the screen
		else if (ask.what == "rate") Call("WG.hudFps.Toggle");
		else if (ask.what == "command") Command(arg.Str());
		else return false;
		return true;
	}
	void Close() {
		ClearPanes();
		menu.reset();
		CloseDocument();
		wasHidden.reset();
	}

	std::unique_ptr<Front::GameMenu> menu;
	bool hooked = false;
	int playing = -1;   // the army I last played; -1 = none, or its defeat is already told
	std::optional<bool> wasHidden;
	std::vector<std::pair<std::string, bool>> parts;
};

} // namespace

KT1_REGISTER_SYSTEM(FrontGame, 8201, FrontGame)

} // namespace KT1
