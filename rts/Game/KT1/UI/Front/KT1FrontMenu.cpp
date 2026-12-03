/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface panel: FrontMenu (version 1, LUA-FREE FRONT). The front end itself: its document, the way between its screens,
// its keys, and the lobby that runs behind them.
//
// Replaces:   LuaUI/frontend/widgets/fe_core.lua, with screens/lobby.lua, lobby/*.lua, lib/native.lua, ui.lua, dialogs.lua, hudparts.lua, launch.lua
// Switch:     mod option kt1_frontmenu = 0 (default) / 1; family front (kt1_fam_front). Unsynced; only in the front end (frontend=1).
// Lua:        the doors of a HUD panel (Host/HudKit.h); LuaUI/frontend/lib/front_glue.lua has what only Lua can do
// Doc:        game-build docs/engine/rules/front.md

#include "FrontLua.h"
#include "FrontPanel.h"
#include "FrontScreens.h"
#include "ScreenStats.h"

#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/KT1Register.h"
#include "Rendering/GlobalRendering.h"
#include "System/Input/KeyInput.h"
#include "System/Log/ILog.h"
#include "lib/lua/include/LuaInclude.h"

#include <SDL_keycode.h>

#include <ctime>

namespace KT1 {
namespace {

namespace M = HudMatch;
namespace F = Core::Front;
using Front::Value;
constexpr char NAME[] = "FrontMenu";

void WorldDrawing(bool on) {
	if (globalRendering != nullptr) globalRendering->drawGround = globalRendering->drawWater = globalRendering->drawSky = on;
}

class FrontMenu final: public Front::FrontPanel {
public:
	FrontMenu(): FrontPanel(PanelInfo(NAME, "LuaUI/frontend/widgets/fe_core.lua")) {}
	~FrontMenu() override { Close(); }

protected:
	HudKit::Entry Doors() const override {
		if (SwitchMode() != Mode::On || M::ModOption("frontend") != "1") return {};
		return {-1900, {   // DESIGN: the widget's layer
			{"step", "", "", {"frontDo.Poll"}},
			{"callin", "KeyPress", "key", {"hudModal.Top", "textFocus", "keyMods.shift"}},
			{"api", "fe.Go", "go"},
			{"api", "fe.Back", "back"},
			{"api", "fe.Recall", "recall"},
			{"api", "fe.CloseDialog", "closedialog"},
			{"api", "fe.DialogKey", "dialogkey"},
			{"shutdown", "", "shutdown"},
			{"lua", "frontmenu"},
		}};
	}
	void Attach() override {
		Close();
		if (M::ModOption("frontend") != "1") return;
		if (!Open("LuaUI/frontend/frontend.rml", {})) {
			LOG_L(L_ERROR, "[FE] the front end's document does not load");
			return Close();
		}
		WorldDrawing(false);               // nothing is under the menus; it outlives this game (owner P0 2026-10-28)
		worldOff = true;
		host->profile = ReadProfile();
		screens["main"] = Front::MakeMain(*host);
		screens["skirmish"] = Front::MakeSkirmish(*host);
		screens["credits"] = Front::MakeCredits(*host);
		screens["options"] = Front::MakeOptions(*host);
		screens["replays"] = Front::MakeReplays(*host);
		screens["firstrun"] = Front::MakeFirstRun(*host);
		screens["stats"] = std::make_unique<Front::Stats>(*host);
		screens["lobby"] = Front::MakeLobby(*host, *screens["skirmish"]);
		HideHud();
		Go("main", true);
		std::string names;
		for (const auto& [name, screen]: screens) names += " " + name;
		LOG("[FE] native screens:%s", names.c_str());
		LOG("[FE] front end ready, world drawing off");
	}
	void Released() override { Close(); }

	void Update(float dt) override {
		if (!host) return;
		host->Tick(dt);
		for (const auto& [name, screen]: screens) {
			if (name == current) screen->Update(dt);
			else screen->Background(dt);     // a lobby room keeps running
		}
		Drain();
		if (asking && GivenOutside()) OutsideRead("the table");
	}
	int Event(const std::string& name) override {
		if (!host) return 0;
		Drain();                           // a click this frame comes before what is asked now
		const int results = Handle(name);
		Drain();
		return results;
	}
	bool Own(const Front::Ask& ask) override {
		const auto arg = ask.args.empty() ? Value() : ask.args[0];
		if (ask.what == "go") Go(arg.Str(), true);
		else if (ask.what == "back") Back();
		else if (ask.what == "echo") LOG("[FE] %s", arg.Str().c_str());
		else return false;
		return true;
	}

private:
	int Handle(const std::string& name) {
		if (name == "shutdown") Close();
		else if (name == "key") {
			lua_pushboolean(L, Key());
			return 1;
		} else if (name == "dialogkey") {
			lua_pushboolean(L, host->DialogKey(static_cast<int>(ArgNumber(0))));
			return 1;
		} else if (name == "recall") {
			const auto& kept = host->Recall(ArgString(0));
			if (kept.IsNil()) lua_pushvalue(L, FIRST + 1);   // the default
			else Front::PushLua(L, kept);
			return 1;
		} else if (name == "state") return State(ArgString(0));
		else if (name == "call") return Access(Find(ArgString(0)));
		else if (name == "launch") return Launch(ArgString(0));
		else if (name == "go") Go(ArgString(0), true);
		else if (name == "back") Back();
		else if (name == "closedialog") host->Close();
		else if (name == "confirm") host->Confirm(ArgString(0), ArgString(1), ArgNil(2) ? Front::T("dlg.confirm") : ArgString(2), [this] { host->Ask("confirmed"); });   // DESIGN: (title, text, yes)
		else if (name == "remember") host->Remember(ArgString(0), Front::ReadLua(L, FIRST + 1));
		else if (name == "blur") host->BlurText();
		else if (name == "outside" && lua_istable(L, FIRST)) {
			host->outside = Front::ReadLua(L, FIRST);
			OutsideRead("the event");
		}
		return 0;
	}
	bool Shift() const { return ArgBool(2) || KeyInput::GetKeyModState(KMOD_SHIFT); }   // DESIGN: the argument place
	// arguments: a HUD dialog on top, a text field, Shift, the key, a repeat
	bool Key() {
		if (!ArgNil(0)) return false;
		const int key = static_cast<int>(ArgNumber(3));   // DESIGN: the arguments' places
		if (!ArgNil(1)) {                    // Esc leaves the text field and closes the dialog it is on; other keys go to the field
			if (key != Front::Key::ESC) return false;
			host->BlurText();
			host->Ask("focus", {Value(false)});
			host->DialogKey(key);
			return true;
		}
		if (ArgBool(4) || host->DialogKey(key)) return true;   // DESIGN: the arguments' places
		auto* screen = Find(current);
		if (screen != nullptr && screen->Key(key, Shift())) return true;
		if (key == Front::Key::ESC) Back();
		return true;
	}
	int State(const std::string& key) {
		if (key == "dialog") lua_pushboolean(L, host->DialogOpen());
		else if (key == "curName") lua_pushstring(L, current.c_str());
		else if (key == "toastT") lua_pushnumber(L, host->ToastLeft());
		else if (key == "worldOff") lua_pushboolean(L, worldOff);
		else if (key == "hudHidden") {
			Value list = Value::Table();
			int n = 0;
			for (const auto& id: hiddenParts) list.Set(++n, id);
			Front::PushLua(L, list);
		} else lua_pushnil(L);
		return 1;
	}
	// what the test drivers ask of a start
	int Launch(const std::string& what) {
		if (what == "LastJoin") {
			const auto& join = host->Recall("lastJoin");
			Front::PushLua(L, F::CanRejoin(join, static_cast<float>(std::time(nullptr))) ? join : Value());
			return 1;
		}
		const auto cfg = F::Config::FromValue(Front::ReadLua(L, FIRST + 1));
		const auto& catalog = host->data.Catalog();
		if (what == "Script") {
			const auto match = F::Resolve(cfg, catalog, [](int n) { return Front::Facts::Pick(n); });
			lua_pushstring(L, F::MatchScript::Text(match, Front::Facts::Script()).c_str());
			return 1;
		}
		const auto v = F::Check(cfg, catalog);
		lua_pushboolean(L, v.ok);
		lua_pushstring(L, v.ok ? "" : Front::T(v.key, Front::One(v.arg)).c_str());
		return 2;   // DESIGN: the verdict and its reason
	}

	// the way between the screens
	Front::Screen* Find(const std::string& name) const {
		const auto s = screens.find(name);
		return s == screens.end() ? nullptr : s->second.get();
	}
	void Go(const std::string& name, bool keep) {
		if (Find(name) == nullptr) return;
		if (auto* s = Find(current)) s->Leave();
		if (keep && !current.empty()) stack.push_back(current);
		current = name;
		host->screen.Clear();
		asking = name == "options" || name == "firstrun";
		openPage = host->firstRunPage;
		host->profile = ReadProfile();
		Find(name)->Enter();
		LOG("[FE] screen %s", name.c_str());
		if (!asking) return;
		AskOutside();                      // the HUD's and the sound's option rows come from Lua, in the same frame
		host->Ask("outside");
	}
	void OutsideRead(const char* from) {
		if (!std::exchange(asking, false)) return;
		LOG("[FE] option rows from %s", from);
		host->firstRunPage = openPage;
		if (auto* s = Find(current)) s->Enter();
	}
	void Back() {
		if (stack.empty()) return;
		const auto name = stack.back();
		stack.pop_back();
		Go(name, false);
	}

	// nothing of the HUD belongs under or over a menu
	void HideHud() {
		hiddenParts.clear();
		for (const char* id: Front::HUD_PARTS) {
			auto* e = HudKit::El(id);
			if (e == nullptr) continue;
			e->SetProperty("display", "none");
			e->SetClass("hidden", true);
			hiddenParts.emplace_back(id);
		}
		Call("WG.hud.SetHidden", {true});
		Command("minimap minimize 1");
		Command("console 0");
	}
	void Close() {
		if (worldOff) WorldDrawing(true);
		worldOff = false;
		ClearPanes();
		screens.clear();
		stack.clear();
		current.clear();
		asking = false;
		CloseDocument();
	}

	std::map<std::string, std::unique_ptr<Front::Screen>> screens;
	std::vector<std::string> stack, hiddenParts;
	std::string current;
	int openPage = 0;                    // the first run's page at its opening
	bool asking = false;                 // the open screen waits for the rows Lua owns
	bool worldOff = false;
};

} // namespace

KT1_REGISTER_SYSTEM(FrontMenu, 8203, FrontMenu)

} // namespace KT1
