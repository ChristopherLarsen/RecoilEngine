/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U06: the session cluster's game menu, the pause rules and the paused badge (code/LuaUI/Widgets/hud_session.lua). The
// game-over panel's texts are asked for by key (i18n.lua is not native yet).

#include "Game/KT1/Core/HudSession/Controls.h"
#include "Game/KT1/Core/HudSession/Menu.h"
#include "Game/KT1/Core/HudSession/Pause.h"
#include "Game/KT1/Core/MatchGuard/Guard.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/UI/HudHost/HudDocument.h"
#include "Game/KT1/UI/HudHost/HudStore.h"

#include "lib/lua/include/LuaInclude.h"

namespace KT1 {
namespace {

namespace S = Core::HudSession;
namespace M = HudMatch;
using HudKit::Class;
constexpr char NAME[] = "HudSession";
constexpr float RESUMED_S = 2.0f;     // DESIGN: seconds the resumed announcement stays

class HudSession final: public HudKit::Panel {
public:
	HudSession(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_session.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-40, {   // DESIGN: the widget's layer
			{"api", "hudSession.MenuOpen", "menuopen"},
			{"api", "hudSession.SetMenu", "menu"},
			{"api", "hudSession.Reveal", "reveal"},
			{"api", "hudSession.Paused", "paused"},
			{"action", "menu", "menu"},
			{"action", "tabdisplay", "tabs"},
			{"action", "multifunction", "maptools"},
			{"action", "pausegame", "pause"},
			{"on", "hidden", "hidden"},
			{"on", "modalopen", "modalopen"},
			{"callin", "GamePaused", "gamepaused"},
			{"callin", "GameOver", "ended"},
			{"take", "session"},
			{"start", "", "start"},
		}};
	}
	void Attach() override {
		menu = {};
		paused = M::Paused();
		PaintControls();
		OnClick("sc-menu", [this] {
			if (!ClockClick()) return;
			if (Bulkhead()) SetRow(!menu.row);
			else SetMenu(!menu.list);
		});
		OnClick("gm-resume", [this] { SetMenu(false); });
		// menu items run only once the drop-down has closed (RE UI-516)
		OnClick("gm-options", [this] { Item("options"); });
		OnClick("gm-keys", [this] { Item("keyeditor"); });
		OnClick("gm-notify", [this] { Item("notify"); });
		OnClick("gm-quit", [] { Command("quitforce"); });
		if (Bulkhead()) {
			OnClick("mn-game", [this] { if (ClockClick()) SetMenu(!menu.list); });
			OnClick("mn-edit", [this] {
				if (!ClockClick()) return;
				SetRow(false);
				Call("WG.actions.Run", {std::string("hud_edit")});
			});
			for (const char* id: {"sc-shot", "sc-fps", "sc-eye", "png-economy"}) OnClick(id, [this] { SetMenu(false); });   // their own panels act on them
		}
		OnClick("go-quit", [] { Command("quitforce"); });
	}
	void Taken() override {
		if (const auto* e = HudKit::El("sc-menu")) menu.list = !Bulkhead() && e->IsClassSet("on");   // as the Lua left it
		paused = M::Paused();
		if (paused && !pausedAt) pausedAt = HudKit::Now();
		PaintMenu();
		ShowPaused();
		ShowPauseControl();
	}
	void Update(float dt) override {
		if (since += dt; since >= LOOK_EVERY) {   // the army may be lost, or the last other player gone
			since = 0.0f;
			ShowPauseControl();
		}
		menu.ClicksDrained();   // Panel::DoStep has delivered the queued document events
		if (menu.row) Unfold();
		if (bannerAt && !paused && HudKit::Now() - *bannerAt >= RESUMED_S) {
			bannerAt.reset();
			ShowPaused();
		}
	}
	int Event(const std::string& name) override {
		if (name == "tabs") ToggleControls(S::Group::Tabs);
		else if (name == "maptools") ToggleControls(S::Group::Map);
		else if (name == "reveal") Reveal(ArgBool(0));
		else if (name == "menu") SetMenu(ArgNil(0) ? !menu.list : ArgBool(0));
		else if (name == "modalopen") {
			menu.ModalOpened();
			PaintMenu();
		} else if (name == "menuopen") {
			lua_pushboolean(L, menu.list);
			return 1;
		} else if (name == "allowance") {
			few = ArgNumber(0, few);
			ShowPauseControl();
		} else if (name == "pause") TogglePause();
		else if (name == "hidden") {
			PaintControls();
			PaintMenu();
			ShowPaused();
		} else if (name == "gamepaused") GamePaused(static_cast<int>(ArgNumber(0, -1)), ArgBool(1));
		else if (name == "paused") {
			lua_pushboolean(L, paused);
			return 1;
		} else if (name == "start") Command("endgraph 0");   // the game-over panel replaces the engine's end-of-game statistics box
		else if (name == "ended") Ended();
		else if (name == "answer") HudKit::Text(ArgString(0), ArgString(1));
		else if (name == "gameover") {
			gameOver = true;
			ShowPauseControl();
		}
		return 0;
	}

private:
	void PaintControls() {
		controls.Paint(hidden, [this](const char* id, bool show) {
			if (Bulkhead()) {              // the others are in the menu, and the pings always stay
				if (std::string_view(id) == "pingbar") HudKit::Class(id, "hidden", hidden);
				return;
			}
			if (auto* e = HudKit::El(id)) {
				e->SetClass("hidden", !show);
				// Layout C specifies display on the ping strip and session buttons more strongly than .hidden.
				if (show) e->RemoveProperty("display");
				else e->SetProperty("display", "none");
			}
		});
	}
	void Reveal(bool tools) {
		if (hidden) return;
		controls.Reveal(tools);
		PaintControls();
	}
	void ToggleControls(S::Group group) {
		if (Bulkhead() && group == S::Group::Tabs) {
			if (!hidden) SetRow(!menu.row);
			return;
		}
		if (!controls.Toggle(group, hidden)) return;
		if (group == S::Group::Tabs && !controls.tabs) {
			SetMenu(false);
			Call("WG.hudRelations.Close");
			Call("WG.hudFps.SetOpen", {false});
			Call("WG.hudTools.SetOpen", {false});
		} else if (group == S::Group::Map && !controls.map) {
			Call("WG.hudPings.Cancel");
			Call("WG.hudTools.SetOpen", {false});
		}
		PaintControls();
	}

	// the winning allied teams are the arguments
	void Ended() {
		gameOver = true;
		ShowPauseControl();
		bool won = false;
		for (int i = 0; !ArgNil(i); ++i) won |= static_cast<int>(ArgNumber(i)) == M::MyAllyTeam();
		const auto how = M::String(M::GameParam("mch_end_how"));   // game_end.lua
		AskText("go-title", how == "draw" ? "game.draw" : M::Watches() ? "game.match_over" : won ? "game.victory" : "game.defeated");
		if (!how.empty()) AskText("go-text", "game.end_how." + how);
		else HudKit::Text("go-text", M::Watches() ? "" : won ? "Every enemy army is defeated." : "Your army is defeated.");
		Class("gameover", "hidden", false);
	}
	void AskText(const char* id, const std::string& key) {
		Call("WG.hudNative.Ask", {std::string(NAME), std::string(id), std::string("text"), key});
	}
	bool ClockClick() const { return menu.AcceptClick(HudCore::BlocksGameMenu(L)); }
	void SetMenu(bool open) {
		if (open && HudCore::BlocksGameMenu(L)) return;
		if (open && !menu.list) {
			if (hidden) return;
			Reveal(false);
			Call("WG.hudRelations.Close");
			Call("WG.hudTools.SetOpen", {false});
		}
		menu.List(open);
		PaintMenu();
	}
	void SetRow(bool open) {
		if (open && HudCore::BlocksGameMenu(L)) return;
		menu.Row(open);
		PaintMenu();
	}
	void PaintMenu() {
		Class("gamemenu", "hidden", !menu.list || hidden);
		Class("sc-menu", "on", Bulkhead() ? menu.row : menu.list);
		if (!Bulkhead()) return;
		Class("pan-clk", "menu", menu.row);
		Class("mn-game", "on", menu.list);
		if (menu.row) Unfold();
	}
	void Unfold() {                       // to the side with room; the panel can be moved meanwhile
		auto* pan = HudKit::El("pan-clk");
		const float dp = HudKit::DpRatio();
		if (pan != nullptr && dp > 0.0f)
			Class("pan-clk", "flip", S::UnfoldsLeft(pan->GetAbsoluteLeft() / dp, pan->GetOffsetWidth() / dp, HudKit::ViewSize().width / dp));
	}
	void Item(const char* action) {
		SetMenu(false);
		Call("WG.actions.Run", {std::string(action)});
	}

	S::PauseState State() const {
		int humans = 0, connected = 0;
		for (const auto& p: M::Players()) connected += p.active, humans += p.active && !p.spectator;
		S::PauseState s;
		s.replay = M::Replay();
		s.solo = humans <= 1 && M::ModOption("mch_t3_multi") != "1";
		s.observer = M::Spectating();
		s.alone = connected <= 1 && M::ModOption("mch_t3_multi") != "1";
		s.gameOver = gameOver;
		s.paused = M::Paused() || M::ReplayPaused();   // a replay stands still on its own, the match in it does not know
		s.used = used;
		const auto legacy = M::ModOption("pause");
		const auto allowance = Core::MatchGuard::Allowance(M::String(M::GameParam("mch_timeouts")),
			legacy.empty() ? M::ModOption("opt_pause") : legacy, static_cast<int>(few));
		if (allowance) s.allowance = static_cast<float>(*allowance);
		s.mine = pausedBy == M::MyPlayer();
		s.elapsed = pausedAt ? HudKit::Now() - *pausedAt : 0.0f;
		return s;
	}
	static constexpr float LOOK_EVERY = 0.5f;   // DESIGN: seconds
	void ShowPauseControl() {   // UIA-102: a player waiting to resume can still request it in chat.
		const auto s = State();
		Class("cb-pause", "disabled", s.paused ? s.observer && !s.replay && !s.alone : !S::CanPause(s));
	}
	void TogglePause() {
		const auto s = State();
		if (s.paused) {
			const auto resume = S::CanResume(s);
			if (resume.ok) Command("pause 0");
			else if (resume.wait) Command(Core::HudKit::Fmt("say Wants to resume; can resume in %d s.", *resume.wait));   // UIA-103
		} else if (S::CanPause(s)) {
			Command("pause 1");
		}
	}
	void ShowPaused() {
		const bool resumed = bannerAt && HudKit::Now() - *bannerAt < RESUMED_S;
		const bool visible = (paused || resumed) && !hidden;
		Class("paused", "hidden", !visible);                        // L5: the paused cue hides with the UI
		Class("hud", "is-paused", visible);                         // keep the alert slot clear through the resumed banner
		Class("hud", "pause-attributed", visible && attributed);
		Class("hud", "pauseglow", paused && !hidden);                // #28: screen glow while paused
	}
	void GamePaused(int player, bool isPaused) {
		paused = isPaused;
		pausedBy = paused ? player : -1;
		if (paused) pausedAt = HudKit::Now();
		else pausedAt.reset();
		const bool byMe = player == M::MyPlayer();
		if (paused && byMe) used += 1.0f;
		const auto who = M::Player(player);
		attributed = !byMe && who && !who->name.empty();
		if (auto* e = HudKit::El("paused")) {
			std::string text;
			for (const char c: Core::HudKit::Esc(S::Banner(paused, byMe, who ? who->name : std::string())))
				text += c == '\n' ? std::string("<br/>") : std::string(1, c);
			e->SetInnerRML(text);
		}
		// Plan item 14: no "say" echo. The engine already tells every client "<name> paused/unpaused the game", and the
		// banner shows it; the extra chat line was a duplicate (S::ChatLine stays for its tests).
		if (!paused) bannerAt = HudKit::Now();
		ShowPaused();
		ShowPauseControl();
	}

	S::Controls controls;
	S::Menu menu;
	bool paused = false, gameOver = false, attributed = false;
	float used = 0.0f, few = 0.0f, since = 0.0f;
	int pausedBy = -1;
	std::optional<float> pausedAt, bannerAt;
};

} // namespace

KT1_REGISTER_SYSTEM(HudSession, 8050, HudSession)

} // namespace KT1
