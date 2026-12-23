/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "Game/KT1/UI/HudHost/HudProfile.h"
#include "GameMenu.h"

#include "FrontScreens.h"
#include "GameCheats.h"

#include "Game/GameVersion.h"
#include "Game/KT1/Core/Front/Launch.h"
#include "Game/KT1/Core/Front/Options.h"
#include "Game/KT1/Core/MatchOptions/UnitPresets.h"
#include "Game/KT1/Core/Front/Saves.h"
#include "Game/KT1/Core/Front/Score.h"
#include "Game/KT1/Core/HudSession/Pause.h"
#include "Game/KT1/Host/HudMatchReads.h"
// KT1 lint: allow draw-sim-include the game's name, fixed before the match
#include "Sim/Misc/ModInfo.h"

#include <algorithm>

namespace KT1::Front {
namespace {

namespace F = Core::Front;
namespace M = HudMatch;

constexpr float LONG = 30.0f;                 // KT1 lint: allow frame-literal seconds a restart's toast stays
constexpr float SHORT = 3.0f, WHY = 4.0f;     // DESIGN: seconds of the toasts

// A spectator or a disconnected peer still makes this a network game.
bool Several() { return !M::Replay() && M::Players().size() > 1; }
std::optional<F::Config> RestartSetup(const Value& last) {
	if (!last.IsTable()) return std::nullopt;
	auto cfg = F::Config::FromValue(last);
	// A disconnect or defeat can leave just one active army in a multiplayer session.
	if (!F::CanRematch(cfg, M::Replay(), M::Players().size(), M::MapName())) return std::nullopt;
	return cfg;
}
std::string How() { return M::String(M::GameParam("mch_end_how")); }
std::string Row(const std::string& label, const std::string& value) {
	return "<div class=\"fe-row\"><div class=\"fe-label\">" + Esc(label) + "</div><div class=\"fe-value\" style=\"width: 400dp; text-align: left;\">" + Esc(value) + "</div></div>";
}
const char* Colour(const std::string& outcome) { return outcome == "victory" ? "win" : outcome == "defeat" ? "lose" : ""; }

} // namespace

GameMenu::GameMenu(Host& h): files(h), host(h), options(MakeOptions(h)), stats(std::make_unique<Stats>(h)), banner(h, "ig-banner") {}

Screen* GameMenu::Find(const std::string& name) {
	if (name == "options") return options.get();
	return name == "stats" ? stats.get() : nullptr;
}
void GameMenu::Update(float dt) {
	files.Update(dt);
	host.Tick(dt);
	if (auto* s = Find(page)) s->Update(dt);
}
bool GameMenu::Key(int key, bool shift) {
	if (!host.DialogOpen() && page.empty()) return false;
	if (host.DialogKey(key)) return true;
	auto* s = Find(page);
	if (s != nullptr && s->Key(key, shift)) return true;
	if (key == Key::ESC) Back();
	return true;
}

// Pages: over the match; the HUD goes while one is up
void GameMenu::ShowPage(const std::string& name) {
	page = name;
	host.Class(host.ids.screen, "hidden", false);
	full(true);
	host.screen.Clear();
	host.Echo("session page " + name);
}
void GameMenu::Go(const std::string& name) {
	if (name == "options") {                   // the HUD's option rows first
		wantOptions = true;
		host.Ask("outside");
	} else if (auto* s = Find(name)) {
		ShowPage(name);
		s->Enter();
	}
}
void GameMenu::OutsideRead() {
	if (!std::exchange(wantOptions, false)) return;
	ShowPage("options");
	options->Enter();
}
void GameMenu::Back() {
	if (page.empty()) return;
	if (page == "stats" && finalResults) return Leave();
	if (auto* s = Find(page)) s->Leave();
	page.clear();
	host.screen.Clear();
	host.Class(host.ids.screen, "hidden", true);
	full(false);
	if (std::exchange(menuReturn, false)) host.Ask("menu");
}

// Leaving the match
void GameMenu::ReturnToMenu() {
	host.Remember("lastJoin", Value(false));   // T24: a match left normally is not one to rejoin
	if (!CanMenu()) return host.Toast(T("launch.not_from_frontend"), WHY);
	const auto& catalog = host.data.Catalog();
	const auto side = catalog.sides.empty() ? std::string() : catalog.sides.front();
	host.Restart("menu", "app.returning", F::MenuScript(catalog.maps.front().name, side, host.Folder(), host.ConfigFile(), Facts::MenuScript()));
	host.Echo("returning to the main menu");
	host.Toast(T("game.returning"), LONG);
}
void GameMenu::Rematch() {
	const auto cfg = RestartSetup(host.Recall("lastMatch"));
	if (!cfg) return host.Toast(T("game.no_setup"), SHORT);
	const auto& catalog = host.data.Catalog();
	if (const auto v = F::Check(*cfg, catalog, true); !v.ok) return host.Toast(T(v.key, One(v.arg)), WHY);
	host.Toast(T("game.restarting"), LONG);
	const auto match = F::Resolve(*cfg, catalog, [](int n) { return Facts::Pick(n); });
	host.RememberFolders();
	host.Restart("start", "app.starting_match", F::MatchScript::Text(match, Facts::Script()));
}
void GameMenu::Leave() {
	if (CanMenu()) ReturnToMenu();
	else Quit();
}
// owner bug 2026-12-19: the score screen after the game ends (or is ended from the menu) has no way back into the match:
// Close and Esc go to the main menu
void GameMenu::Results(bool final) {
	finalResults = final || ended;
	StatsOptions o;
	o.outcome = outcome;
	o.winners = winners;
	o.continueLabel = T(CanMenu() ? "game.continue" : "game.quit");
	o.go = [this] { Leave(); };
	if (RestartSetup(host.Recall("lastMatch"))) o.rematch = [this] { Rematch(); };
	o.close = finalResults ? Fn([this] { Leave(); }) : Fn([this] { Back(); });
	host.Class("ig-banner", "hidden", true);
	ShowPage("stats");
	stats->Show(std::move(o));
}

// the match info (UI-SPEC 9.1): scenario, version, rules, mod options
// PARITY (UI7): F12 shows the map and the match options and takes them away again (lua.nx2 lua/keymap/defaultKeyMap.lua:34)
void GameMenu::ToggleInfo() {
	if (infoOpen) host.DialogKey(Key::ESC);
	else if (!host.DialogOpen() && page.empty()) Info();
}
void GameMenu::Info() {
	std::string t = Head(T("game.scenario")) + Row(T("game.info_map"), M::MapName()) + Row(T("game.info_game"), modInfo.humanName + " " + modInfo.version)
		+ Row(T("game.info_build"), Facts::Build().Short()) + Row(T("game.info_engine"), SpringVersion::GetFull())
		+ Row(T("game.info_session"), T(M::Replay() ? "game.session_replay" : "game.session_skirmish")) + Head(T("game.match_options"));
	const auto list = M::ModOptions();
	std::map<std::string, std::string> options(list.begin(), list.end());
	// Use the same labels and choices as setup. Omitted choices still have a value.
	for (const auto& row: F::SkirmishOptions(Facts::Development())) {
		auto shown = F::MatchValue(row, options);
		for (const auto& choice: row.choices) {
			if (choice.value.Text() != shown) continue;
			if (!choice.text.empty()) shown = T(choice.text, One(shown));
			break;
		}
		if (row.key == "restrictions" && shown == "none") shown = T("skirmish.preset.none");
		t += Row(row.literal ? row.label : T(row.label), shown);
		options.erase(row.key);
		options.erase("opt_" + row.key);
	}
	for (const auto& [raw, value]: options) {
		if (raw.empty() || raw.starts_with("setup_") || raw.starts_with("m0_") || raw.starts_with("fe_") || raw == "frontend") continue;
		std::string key = raw;
		if (key.starts_with("kt1_") || key.starts_with("opt_")) key.erase(0, 4);
		if (key.starts_with("restrict_")) {
			for (auto item: F::Split(value, ',')) {
				if (item.empty()) continue;
				if (key == "restrict_presets") {
					for (const auto& preset: Core::MatchOptions::UNIT_PRESETS) {
						if (item != preset.key) continue;
						item = T("skirmish.restr.p." + item);
						break;
					}
				} else std::replace(item.begin(), item.end(), '_', ' ');
				t += Row(T("skirmish.restr.banned"), item);
			}
			continue;
		}
		std::replace(key.begin(), key.end(), '_', ' ');
		if (!key.empty()) key[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(key[0])));
		t += Row(key, value);
	}
	Dialog d;
	d.title = T("game.match_info");
	d.wide = true;
	d.html = "<div class=\"dlg-list\" style=\"height: 300dp;\">" + t + "</div>";
	d.buttons.push_back({.label = T("game.close"), .primary = true, .cancel = true});
	d.onClose = [this] { infoOpen = false; };
	infoOpen = true;
	host.Open(std::move(d));
}

// The game menu (also the pause menu)
void GameMenu::AddMatch(std::vector<Item>& items, bool replay, bool several, int recallVote) {
	if (!replay && !ended && !M::Spectating()) {   // MCH-002 R5, MCH-020; the match-end rule decides. R7: no resign item, a player leaves (AddLeave)
		const auto send = [this](const char* message) { return [this, message] { host.Ask("rules", {Value(message)}); }; };
		if (recallVote == 1) {
			items.push_back({"game.vote_yes", send("mch:vote:1"), true});
			items.push_back({"game.vote_no", send("mch:vote:0")});
		}
		items.push_back({"game.offer_draw", [this, send] {
			send("mch:draw:1")();
			host.Toast(T("game.draw_offered"), SHORT);
		}});
	}
	if (!replay && !several && RestartSetup(host.Recall("lastMatch")))
		items.push_back({"game.restart", [this] { host.Confirm(T("game.restart"), T("game.restart_text"), T("game.restart"), [this] { Rematch(); }); }});
}
// a question; a running match of one player offers to save first
void GameMenu::AskFirst(const char* title, const char* text, const char* yes, bool plain, const Fn& go) {
	if (plain) return host.Confirm(T(title), T(text), T(yes), go);
	Dialog d;
	d.title = T(title);
	d.text = T(text);
	d.buttons.push_back({.label = T(yes), .primary = true, .fn = go});
	d.buttons.push_back({.label = T("game.save_first"), .fn = [this, go] { files.SaveDialog(go); }});
	d.buttons.push_back({.label = T("game.cancel"), .cancel = true});
	host.Open(std::move(d));
}
void GameMenu::EndGame(bool replay) {
	AskFirst(replay ? "game.end_replay" : "game.end_game", "game.end_text", "game.end", replay || ended, [this] {
		if (!ended) outcome = "unknown";
		Results(true);
	});
}
void GameMenu::AddLeave(std::vector<Item>& items, bool replay, bool several) {
	if (!several || replay) items.push_back({replay ? "game.end_replay" : "game.end_game", [this, replay] { EndGame(replay); }});
	else if (CanMenu()) items.push_back({"game.leave_match", [this] {
		host.Confirm(T("game.leave_match"), T("game.leave_text"), T("game.leave_match"), [this] { ReturnToMenu(); });
	}});
	items.push_back({"game.quit_desktop", [this, plain = replay || several || ended] {
		if (HudProfile::Flag("quickexit")) return Quit();
		AskFirst("game.quit_desktop", "game.quit_text", "game.quit", plain, [this] { Quit(); });
	}});
}
// UI-358: use the same session screens and confirmations as F10, including the score page on end-mission.
void GameMenu::ChatCommand(const std::string& command, const std::string& slot) {
	if (host.DialogOpen() || !page.empty()) return;
	if (!CanLoad() || M::Players().size() > 1 || (command == "save" && !CanSave()))
		return host.Toast("This command requires a single-player match.", SHORT);
	if (command == "save" || command == "load") files.ChatSlot(command == "save", slot);
	else if (command == "restart") {
		if (!RestartSetup(host.Recall("lastMatch"))) return host.Toast(T("game.no_setup"), SHORT);
		host.Confirm(T("game.restart"), T("game.restart_text"), T("game.restart"), [this] { Rematch(); });
	} else if (command == "end-mission") EndGame(false);
}

void GameMenu::Open(int recallVote) {
	if (host.DialogOpen() || !page.empty()) return;
	const bool replay = M::Replay(), several = Several(), paused = M::Paused();
	std::vector<Item> items;
	const auto action = [this](const char* name) { return [this, name] { host.Ask("action", {Value(name)}); }; };
	const bool resume = paused && (replay || !several || !M::Spectating());   // a lone observer runs the match
	if (resume) items.push_back({"game.resume", [this] {
		// Another player may already have resumed while the menu was open. Use the HUD's normal resume rules.
		if (M::Paused()) host.Ask("action", {Value("pausegame")});
	}, true});
	if (!replay && !several) {
		items.push_back({"game.save_title", [this] { files.SaveDialog({}); }, false, ended});
		items.push_back({"game.load_title", [this] { files.LoadDialog(); }});
	}
	if (several) items.push_back({"game.connection", [] { Core::HudSession::ConnectionAsk::open = true; }});
	items.push_back({"game.save_replay", [this] { files.SaveReplayDialog(); }, false, replay ? M::LocalReplay().empty() : M::DemoName().empty()});
	if (replay) {
		items.push_back({"game.load_replay", [this] { files.ReplayDialog(); }});
		items.push_back({"game.restart_replay", [this] {
			host.Confirm(T("game.restart_replay"), T("game.restart_replay_text"), T("game.restart"), [this] { files.RestartReplay(-1, false); });
		}, false, M::LocalReplay().empty()});
	}
	items.push_back({"game.options", [this] {
		menuReturn = true;
		Go("options");
	}});
	items.push_back({"game.key_bindings", action("keyeditor")});
	items.push_back({"game.notifications", action("notify")});
	items.push_back({"game.match_info", [this] { Info(); }});
	if (!replay && M::Cheating()) items.push_back({"game.cheats", [this] { OpenCheats(host, cheats); }});
	AddMatch(items, replay, several, recallVote);
	AddLeave(items, replay, several);
	Dialog d;
	d.title = T(paused ? "game.paused" : "game.menu");
	d.menu = true;
	for (auto& i: items) d.buttons.push_back({.label = T(i.key), .primary = i.primary, .disabled = i.disabled, .fn = std::move(i.fn)});
	d.buttons.push_back({.label = T("game.close"), .primary = !resume, .cancel = true});
	host.Open(std::move(d));
	host.Echo(paused ? "game menu opened (paused)" : "game menu opened");
}
// #32 (REQ)
bool GameMenu::CanSave() const { return F::Saves::CanSave(Several(), ended, M::Replay()); }
bool GameMenu::CanLoad() const { return F::Saves::CanLoad(Several(), M::Replay()); }

// The end of the game: a banner; the player keeps watching until they leave (UI-SPEC 9.3)
void GameMenu::Banner() {
	const auto how = How();
	const bool known = outcome == "victory" || outcome == "draw";
	const auto word = T(M::Replay() ? "game.replay_over" : known ? "game." + outcome : outcome == "defeat" ? "game.defeated" : "game.match_over");
	std::string names;                         // an observer has no result of their own: say whose match it was
	if (M::Watches()) for (const auto& army: M::Armies()) {
		if (!army.gaia && std::find(winners.begin(), winners.end(), army.allyTeam) != winners.end()) names += (names.empty() ? "" : ", ") + army.name;
	}
	banner.On("ig-results", [this] { host.Confirm(T("game.results"), T("game.results_text"), T("game.show_results"), [this] { Results(); }); });
	banner.Html(std::string("<div class=\"fe-result ") + Colour(outcome) + "\">" + Esc(word) + "</div>" + (how.empty() ? std::string() : "<div class=\"fe-note\">" + TE("game.end_how." + how) + "</div>")
		+ (names.empty() ? std::string() : "<div class=\"fe-note\">" + Esc(T("game.won_by", One(names))) + "</div>")
		+ "<div class=\"fe-note\">" + T("game.keep_watching") + "</div>" + Button("ig-results", T("game.results"), "primary"));
	host.Class("ig-banner", "hidden", false);
}
void GameMenu::Out() {
	if (ended) return;
	banner.On("ig-watch", [this] { host.Class("ig-banner", "hidden", true); });
	banner.Html(std::string("<div class=\"fe-result ") + Colour("defeat") + "\">" + Esc(T("game.defeated")) + "</div>"
		+ "<div class=\"fe-note\">" + T("game.keep_watching") + "</div>" + Button("ig-watch", T("game.close"), "primary"));
	host.Class("ig-banner", "hidden", false);
	host.Echo("defeated: watching the rest of the match");
}
void GameMenu::Over(const std::vector<int>& won, int playedSide, bool dead) {
	winners = won;
	outcome = F::Score::Banner(playedSide, dead, won, How());
	ended = true;
	host.Echo("game over: " + outcome);
	Banner();
}

} // namespace KT1::Front
