/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface panel: FrontGame (version 1, LUA-FREE FRONT). The session screens inside a match: the game menu, saves and
// replays, the options over the match, the end of the game with its banner and the score screen.
//
// Replaces:   LuaUI/frontend/widgets/fe_ingame.lua, with screens/options.lua and stats.lua, lib/dialogs.lua, hudparts.lua
// Switch:     mod option kt1_frontgame = 0 (default) / 1; family front (kt1_fam_front). Unsynced; not in the front end itself.
// Lua:        the doors of a HUD panel (Host/HudKit.h); LuaUI/frontend/lib/front_glue.lua has what only Lua can do
// Doc:        game-build docs/engine/rules/front.md

#include "FrontLua.h"
#include "GameMenu.h"

#include "Game/KT1/Core/Front/Saves.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/KT1Register.h"
#include "Rendering/GlobalRendering.h"
#include "Rml/Backends/RmlUi_Backend.h"
#include "System/FileSystem/FileHandler.h"
#include "System/Input/KeyInput.h"
#include "lib/lua/include/LuaInclude.h"

#include <SDL_keycode.h>

namespace KT1 {
namespace {

namespace M = HudMatch;
using Front::Value;
constexpr char NAME[] = "FrontGame";
constexpr const char* DOCUMENT = "LuaUI/frontend/ingame.rml";
constexpr const char* GLUE = "WG.frontDo.";
// the HUD's parts that hiding the HUD leaves drawn (hudparts.lua)
constexpr const char* PARTS[] = {"lcol", "rcol", "chatfeed", "chatline", "minimap", "cmdblock", "selstrip", "clockbar", "alerts", "caption", "ucard", "bands", "offer", "paused",
	"gameover", "connection"};

HudKit::Value ToKit(const Value& v) {
	switch (v.kind) {
		case Value::Kind::Bool: return v.b;
		case Value::Kind::Number: return v.n;
		case Value::Kind::String: return v.s;
		default: return std::monostate{};
	}
}

class FrontGame final: public HudKit::Panel {
public:
	FrontGame(): Panel(PanelInfo(NAME, "LuaUI/frontend/widgets/fe_ingame.lua")) {}
	~FrontGame() override { Close(); }

protected:
	HudKit::Entry Doors() const override {
		if (SwitchMode() != Mode::On || M::ModOption("frontend") == "1" || M::ModOption("setup_menu") == "1") return {};
		return {-1100, {   // DESIGN: the widget's layer
			{"step", "", "", {"hudSession.MenuOpen", "actions"}},
			{"callin", "GameOver", "over"},
			{"callin", "KeyPress", "key", {"hudModal.Top", "textFocus"}},
			{"api", "feGame.OpenMenu", "openmenu"},
			{"api", "feGame.Go", "go"},
			{"api", "feGame.Back", "back"},
			{"api", "feGame.SaveDialog", "savedialog"},
			{"api", "feGame.CloseDialog", "closedialog"},
			{"api", "feGame.GameOverTest", "over"},
			{"api", "feGame.RestartReplay", "restartreplay"},
			{"lua", "frontgame"},
		}};
	}
	// a match was opened from the front end with its world switched off
	void Attach() override {
		globalRendering->drawGround = globalRendering->drawWater = globalRendering->drawSky = true;
		Close();
		auto* context = RmlGui::GetContext("hud");
		auto* opened = context == nullptr ? nullptr : context->LoadDocument(DOCUMENT);
		if (opened == nullptr) return;
		document = opened->GetObserverPtr();
		opened->Show();
		host = std::make_unique<Front::Host>(Front::HostIds{"ig-body", "ig-full", "ig-dialog", "ig-modal", "ig-toast"});
		if (!host->Attach()) return Close();
		host->overlay = true;
		host->profile = ReadProfile();
		menu = std::make_unique<Front::GameMenu>(*host);
		menu->full = [this](bool on) { Full(on); };
		hooked = false;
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
		if (ArgBool(0)) {
			Call("WG.hudSession.SetMenu", {false});
			OpenMenu();
		}
		if (menu->Ended()) HudKit::Class("gameover", "hidden", true);   // the banner replaces the HUD's panel
		Drain();
	}
	int Event(const std::string& name) override {
		if (!menu) return 0;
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
		if (name == "call") return Access();
		if (name == "restartreplay") {
			lua_pushboolean(L, menu->files.RestartReplay(static_cast<int>(ArgNumber(0, -1.0f)), ArgBool(1)));
			return 1;
		}
		if (name == "over") Over();
		else if (name == "openmenu") OpenMenu();
		else if (name == "menuaction") MenuAction();
		else if (name == "go") menu->Go(ArgString(0));
		else if (name == "back") menu->Back();
		else if (name == "savedialog") menu->files.SaveDialog({});
		else if (name == "closedialog") host->Close();
		else if (name == "quicksave") QuickSave();
		else if (name == "quickload") QuickLoad();
		else if (name == "blur") host->BlurText();
		else if (name == "outside" && lua_istable(L, FIRST)) {
			host->outside = Front::ReadLua(L, FIRST);
			menu->OutsideRead();
		}
		return 0;
	}
	// arguments: a HUD dialog on top, a text field, the key, a repeat
	bool Key() {
		if ((!host->DialogOpen() && !menu->Page()) || !ArgNil(0) || !ArgNil(1)) return false;
		if (ArgBool(3)) return true;   // DESIGN: the arguments' places
		return menu->Key(static_cast<int>(ArgNumber(2)), KeyInput::GetKeyModState(KMOD_SHIFT));   // DESIGN: the arguments' places
	}
	int State(const std::string& key) {
		if (key == "dialog") lua_pushboolean(L, host->DialogOpen());
		else if (key == "curName" && menu->Page()) lua_pushstring(L, menu->PageName().c_str());
		else if (key == "toastT") lua_pushnumber(L, host->ToastLeft());
		else lua_pushnil(L);
		return 1;
	}
	int Access() {
		auto* screen = menu->Find(ArgString(0));
		if (screen == nullptr) return 0;
		std::vector<Value> args;
		for (int i = FIRST + 2; i <= lua_gettop(L); ++i) args.push_back(Front::ReadLua(L, i));   // DESIGN: after the screen and the access
		const auto results = screen->Call(ArgString(1), args);
		for (const auto& r: results) Front::PushLua(L, r);
		return static_cast<int>(results.size());
	}
	void Over() {
		std::vector<int> winners;
		for (int i = 0; !ArgNil(i); ++i) winners.push_back(static_cast<int>(ArgNumber(i)));
		menu->Over(winners);
	}
	void OpenMenu() {
		host->profile = ReadProfile();
		menu->Open(static_cast<int>(M::Float(M::TeamParam(L, M::MyTeam(), "mch_recall_vote"), 0.0f)));
	}
	void MenuAction() {
		if (host->DialogCancels()) host->Close();
		else OpenMenu();
	}
	void QuickSave() {
		if (menu->CanSave()) menu->files.Save(Core::Front::QUICK_SAVE);
		else host->Echo("quick save not available");
	}
	void QuickLoad() {
		const auto file = std::string("Saves/") + Core::Front::QUICK_SAVE + ".ssf";
		if (!menu->CanLoad()) host->Echo("quick load not available");
		else if (!CFileHandler::FileExists(file, SPRING_VFS_RAW)) host->Echo("no quick save");
		else menu->files.Load(file);
	}

	// the HUD goes under a page and comes back as it was
	void Full(bool on) {
		if (on == wasHidden.has_value()) return;
		if (on) {
			wasHidden = hidden;
			parts.clear();
			for (const char* id: PARTS) {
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

	Value ReadProfile() const {
		lua_getfield(L, 1, "profile");
		Value out = Value::Table();
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "fe");
			if (lua_istable(L, -1)) out = Front::ReadLua(L, -1);
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		return out;
	}
	void WriteProfile(const Value& key, const Value& value) const {
		lua_getfield(L, 1, "profile");
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "fe");
			if (!lua_istable(L, -1)) {
				lua_pop(L, 1);
				lua_newtable(L);
				lua_pushvalue(L, -1);
				lua_setfield(L, -3, "fe");     // DESIGN: the profile is under the table and its copy
			}
			Front::PushLua(L, key);
			Front::PushLua(L, value);
			lua_rawset(L, -3);                 // DESIGN: the table is under them
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	void Drain() {
		bool save = false;
		for (auto asks = host->Take(); !asks.empty(); asks = host->Take()) {
			for (const auto& ask: asks) {
				const auto arg = ask.args.empty() ? Value() : ask.args[0];
				if (ask.what == "remember") {
					WriteProfile(arg, ask.args[1]);
					save = true;
				} else if (ask.what == "menu") OpenMenu();
				else if (ask.what == "go") menu->Go(arg.Str());
				else if (ask.what == "back") menu->Back();
				else if (ask.what == "rules") RulesMsg(arg.Str());
				else if (ask.what == "command") Command(arg.Str());
				else Glue(ask);
			}
		}
		if (save) Call("WG.hud.SaveProfile");
	}
	void Glue(const Front::Ask& ask) {
		std::vector<HudKit::Value> args;
		for (const auto& a: ask.args) args.push_back(ToKit(a));
		Call((GLUE + ask.what).c_str(), args);
	}
	void Close() {
		if (host) {                            // the document's listeners point into the screens
			host->screen.Clear();
			host->box.Clear();
		}
		if (auto* d = static_cast<Rml::ElementDocument*>(document.get())) d->Close();
		document.reset();
		menu.reset();
		host.reset();
		wasHidden.reset();
	}

	Rml::ObserverPtr<Rml::Element> document;
	std::unique_ptr<Front::Host> host;
	std::unique_ptr<Front::GameMenu> menu;
	bool hooked = false;
	std::optional<bool> wasHidden;
	std::vector<std::pair<std::string, bool>> parts;
};

} // namespace

KT1_REGISTER_SYSTEM(FrontGame, 8201, FrontGame)

} // namespace KT1
