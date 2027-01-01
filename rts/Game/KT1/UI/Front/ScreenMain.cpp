/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The main menu, the credits, the tutorial's offer and the two games the menu starts itself
// (code/LuaUI/frontend/screens/main.lua, credits.lua, tutorial.lua, showcase.lua).

#include "FrontScreens.h"
#include "GameFiles.h"

#include "Game/KT1/Core/Front/Launch.h"
#include "Game/KT1/Core/HudHost/HudLook.h"

#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/UI/HudHost/HudProfile.h"

#include <algorithm>
#include <ctime>
#include <optional>

namespace KT1::Front {
namespace {

namespace F = Core::Front;

// an entry's button; its strings are main.<word> and main.<word>_help
struct Entry { const char* id; const char* word; const char* target; };
constexpr Entry ENTRIES[] = {{"mm-skirmish", "skirmish", "skirmish"}, {"mm-multi", "multiplayer", "lobby"}, {"mm-load", "load", "load"}, {"mm-replays", "replays", "replays"},
	{"mm-tutorial", "tutorial", "tutorial"}, {"mm-showcase", "showcase", "showcase"}, {"mm-options", "options", "options"},
	{"mm-extras", "extras", "extras"}, {"mm-quit", "quit", "quit"}};
constexpr int COUNT = static_cast<int>(std::size(ENTRIES));

F::Slot Army(const std::string& kind, const std::string& side, int number) {
	F::Slot s;
	s.kind = kind;
	s.faction = side;
	s.team = s.colour = number;
	return s;
}
std::string FirstSide(const Host& host) {
	const auto& sides = host.data.Catalog().sides;
	return sides.empty() ? std::string() : sides.front();
}

class Main final: public Screen {
public:
	explicit Main(Host& h): host(h), th(h), files(h) {}

	void Enter() override {
		th.rerender = [this] { Render(); };
		th.Reset();
		Render();
		if (armed) OfferTutorial();
		else Offer();
	}
	// the first run opens once the HUD's profile is there, which is after the first render
	void Update(float dt) override {
		th.Update();
		files.Update(dt);
		if (!armed || host.DialogOpen()) return;
		armed = false;
		if (!FirstRunDone(host)) host.Go("firstrun");
		else Offer();
	}
	// Up and Down move through the menu; Enter opens the focused entry, or Skirmish
	bool Key(int key, bool shift) override {
		if (Key::Up(key) || Key::Down(key)) {
			Move(Key::Down(key) ? 1 : -1);
			return true;
		}
		if (th.Key(key, shift)) return true;
		if (key == Key::ESC) {               // the root has nothing to go back to: Esc asks to leave (26-007)
			RequestQuit();
			return true;
		}
		if (key != Key::ENTER) return false;
		host.Go("skirmish");
		return true;
	}
	std::vector<Value> Call(const std::string& name, const std::vector<Value>&) override {
		if (name == "StartTutorial") StartTutorial(host);
		if (name == "Focused" && !th.focus.empty()) return {Value(th.focus)};
		return {};
	}

private:
	void Move(int by) {
		int at = -1;
		for (int i = 0; i < COUNT; ++i) if (th.focus == ENTRIES[i].id) at = i;
		if (at < 0) at = by > 0 ? 0 : COUNT - 1;
		else at = (at + by + COUNT) % COUNT;
		th.focus = ENTRIES[at].id;
		Render();
	}
	void Choose(const std::string& target) {
		if (target == "tutorial") host.Confirm(T("tut.menu.title"), T("tut.menu.confirm"), T("tut.menu.start"), [this] { StartTutorial(host); });
		else if (target == "showcase") StartShowcase(host);
		else if (target == "quit") RequestQuit();
		else if (target == "load") files.LoadDialog();
		else host.Go(target);
	}
	// Screen::Leave is also called on navigation. Only explicit Quit and Escape ask to exit.
	void RequestQuit() {
		if (HudProfile::Flag("quickexit")) host.Quit();
		else host.Confirm(T("main.quit"), T("main.quit_text"), T("main.quit"), [this] { host.Quit(); });
	}
	std::string ProfileCard() {
		const auto name = HudProfile::Active();
		host.screen.On("mm-profile", [this] { host.Go("profiles"); });
		return "<div class=\"th-glass mm-card\"><div class=\"th-label\">" + TE("profiles.title") + "</div><div class=\"mm-line\">"
			+ Esc(name.empty() ? T("profiles.first") : name) + "</div>" + th.Btn("mm-profile", T("profiles.change"), "wide") + "</div>";
	}
	std::string Menu() {
		std::string t = "<div class=\"th-glass mm-menu\">";
		for (const auto& e: ENTRIES) {
			const std::string key = std::string("main.") + e.word;
			t += "<div class=\"mm-item\">" + th.Btn(e.id, T(key), std::string("wide mm-btn") + (&e == ENTRIES ? " primary" : "")) + "<div class=\"th-help mm-hint\">"
				+ TE(key + "_help") + "</div></div>";
			host.screen.On(e.id, [this, target = std::string(e.target)] { Choose(target); });
		}
		return t + "</div>";
	}
	std::string LobbyCard() const {
		const auto& c = host.lobbyClass;
		const std::string badge = c == "ok" || c == "warn" || c == "bad" ? "th-" + c : "th-dim";
		return "<div class=\"th-glass mm-card\"><div class=\"th-label\">" + TE("main.multiplayer") + "</div><div class=\"mm-line\"><span class=\"th-tag mm-badge " + badge
			+ "\">" + Esc(host.lobbyBadge) + "</span> " + Esc(host.lobbyText) + "</div></div>";
	}
	std::string LastCard() const {
		const auto& last = host.Recall("lastMatch");
		const auto text = last.Truthy() ? T("main.last_match", Two(last.At("map").Text(), std::to_string(last.At("slots").Length()))) : T("main.no_match");
		return "<div class=\"th-glass mm-card\"><div class=\"th-label\">" + TE("main.last_skirmish") + "</div><div class=\"mm-line\">" + Esc(text) + "</div></div>";
	}
	// a joined game left without returning to the menu (a drop or a crash) can be rejoined
	std::string RejoinCard() {
		const Value join = host.Recall("lastJoin");
		if (!F::CanRejoin(join, static_cast<float>(std::time(nullptr)))) return {};
		const std::string address = join.At("hostIP").Text() + ":" + join.At("port").Text();
		host.screen.On("mm-rejoin", [this, join, address] {
			host.Echo("main menu: rejoining " + address + " as " + join.At("name").Text());
			host.Join(join);
		});
		return "<div class=\"th-glass mm-card\" id=\"mm-rejoin-card\"><div class=\"th-label\">" + TE("main.rejoin_title") + "</div><div class=\"mm-line\">"
			+ TE("main.rejoin_text", Two(address, join.At("name").Text())) + "</div>" + th.Btn("mm-rejoin", T("main.rejoin"), "wide") + "</div>";
	}
	bool Bulkhead() const {
		return Core::HudHost::LookOf(host.Recall(Core::HudHost::LOOK_KEY).Text()) == Core::HudHost::Look::Bulkhead;
	}
	// DESIGN (the mock-up menu.html): the four cards; the names are the units' own
	struct Card { const char* side; const char* picture; const char* commander; const char* tank; const char* giant; };
	static constexpr Card CARDS[] = {{"Human", "hum_cmd_01", "Strider", "Hammer", "Earthmover"}, {"Arachnid", "ara_cmd_01", "Matriarch", "Biter", "Old Mother"},
		{"The Grey", "y_cmd_01", "Cantor", "Chime", "Choir"}, {"Hadean", "z_cmd_01", "Pluton", "Basalt", "Batholith"}};
	std::optional<F::Config> Last() const {
		const auto& last = host.Recall("lastMatch");
		if (!last.IsTable()) return std::nullopt;
		return F::Config::FromValue(last);
	}
	static std::string Fact(const std::string& key, const char* value) {
		return "<div class=\"bk-fact\"><span class=\"k\">" + TE(key) + "</span><span>" + Esc(value) + "</span></div>";
	}
	// the last match again, as the chosen side; without one, the skirmish setup
	void Play(const std::string& side) {
		auto cfg = Last();
		if (!cfg) return host.Go("skirmish");
		for (auto& s: cfg->slots) if (s.kind == "me") s.faction = side;
		const auto& catalog = host.data.Catalog();
		if (!F::Check(*cfg, catalog, true).ok) return host.Go("skirmish");
		const auto match = F::Resolve(*cfg, catalog, [](int n) { return Facts::Pick(n); });
		host.Remember("lastMatch", match.ToValue());
		host.RememberFolders();
		host.Restart("start", "app.starting_match", F::MatchScript::Text(match, Facts::Script()));
	}
	std::string Races() {
		const auto& sides = host.data.Catalog().sides;
		if (std::find(sides.begin(), sides.end(), race) == sides.end()) race = FirstSide(host);
		std::string t;
		int at = 0;
		for (const auto& c: CARDS) {
			if (std::find(sides.begin(), sides.end(), c.side) == sides.end()) continue;
			const std::string id = "mm-race-" + std::to_string(at);
			th.Focusable(id);
			host.screen.On(id, [this, side = std::string(c.side)] {
				race = side;
				Render();
			});
			// DESIGN (the mock-up), percent of the width: the first card's left edge and the cards' pitch
			constexpr float LEFT = 31.667f, PITCH = 15.9375f;
			t += "<div class=\"bk-race" + std::string(race == c.side ? " on" : "") + "\" id=\"" + id + "\" style=\"left: " + std::to_string(LEFT + PITCH * at) + "%;\">"
				+ "<img src=\"../../unitpics/" + c.picture + ".png\"/><div class=\"bk-name\">" + Esc(c.side) + "</div><div class=\"bk-bar\"></div><div class=\"bk-facts\">"
				+ Fact("main.bk_commander", c.commander) + Fact("main.bk_tank", c.tank) + Fact("main.bk_giant", c.giant) + "</div></div>";
			++at;
		}
		return t;
	}
	std::string Strip() {
		const auto cfg = Last();
		std::string t = "<div class=\"bk-last\">";
		if (cfg) {
			const auto* map = host.data.Catalog().Find(cfg->map);
			if (map != nullptr && !map->preview.empty() && Facts::Exists(map->preview)) t += "<img src=\"../../" + map->preview + "\"/>";
			t += "<div class=\"bk-what\"><div class=\"bk-small\">" + TE("main.last_skirmish") + "</div><div class=\"bk-map\">" + Esc(cfg->map) + "</div><div class=\"bk-sides\">";
			int mine = 0;
			for (const auto& s: cfg->slots) if (s.kind == "me") mine = s.team;
			int slot = 0;
			const auto army = [&slot](const F::Slot& s, const std::string& label) {
				return std::string("<span><span class=\"sw\" style=\"background-color: ") + F::ColourOf(s.colour, slot).hex + ";\"></span>" + Esc(label) + "</span>";
			};
			for (const auto& s: cfg->slots) {
				++slot;
				if (s.Army() && s.team == mine) t += army(s, s.kind == "me" ? T("main.bk_you", One(race)) : s.faction);
			}
			t += "<span class=\"bk-small\">" + TE("main.bk_against") + "</span>";
			slot = 0;
			for (const auto& s: cfg->slots) {
				++slot;
				if (s.Army() && s.team != mine) t += army(s, s.faction);
			}
			t += "</div></div>";
		} else {
			t += "<div class=\"bk-what\"><div class=\"bk-small\">" + TE("main.last_skirmish") + "</div><div class=\"bk-map\">" + TE("main.no_match") + "</div></div>";
		}
		t += "<div class=\"bk-go\">" + th.Btn("mm-setup", T("main.bk_setup")) + th.Btn("mm-play", T("main.bk_play", One(race)), "primary") + "</div></div>";
		host.screen.On("mm-setup", [this] { host.Go("skirmish"); });
		host.screen.On("mm-play", [this] { Play(race); });
		return t;
	}
	void RenderBulkhead() {
		th.Begin();
		std::string t = "<div class=\"th-screen th\" id=\"mm-root\"><div class=\"bk-title\">" + TE("main.game_name") + "<div class=\"bk-bar\"></div></div>"
			+ "<div class=\"bk-stamp\" id=\"fe-ver\">" + Esc(Facts::BuildLine()) + "<br/>" + TE("main.stamp", One(Facts::GameVersion())) + "</div><div class=\"bk-nav\">";
		int at = 0;
		for (const auto& e: ENTRIES) {
			const std::string key = std::string("main.") + e.word;
			// DESIGN (the mock-up), percent of the plate's height: the first entry and the pitch
			constexpr float TOP = 4.6f, STEP = 10.2f;
			t += "<div class=\"mm-item\" style=\"top: " + std::to_string(TOP + STEP * at++) + "%;\">" + th.Btn(e.id, T(key), "mm-btn") + "<div class=\"mm-hint\">"
				+ TE(key + "_help") + "</div></div>";
			host.screen.On(e.id, [this, target = std::string(e.target)] { Choose(target); });
		}
		t += "</div>" + Races();
		if (const auto rejoin = RejoinCard(); !rejoin.empty()) t += "<div class=\"bk-extra\">" + rejoin + "</div>";
		t += Strip();
		// the profile and the two pages of the extras stay one press away
		t += "<div class=\"bk-links\">" + th.Btn("mm-profile", T("profiles.change")) + th.Btn("mm-credits", T("extras.credits")) + th.Btn("mm-licence", T("extras.licence")) + "</div>";
		host.screen.On("mm-profile", [this] { host.Go("profiles"); });
		host.screen.On("mm-credits", [this] { host.Go("credits"); });
		host.screen.On("mm-licence", [this] { host.Go("licence"); });
		t += Theme::Layer() + "</div>";
		host.screen.Html(t);
		th.Apply();
	}
	void Render() {
		host.Class("fe-body", "bulkhead", Bulkhead());
		if (Bulkhead()) return RenderBulkhead();
		th.Begin();
		// Register controls in visual order so Tab starts at Skirmish on every compiler.
		std::string t = "<div class=\"th-screen th\" id=\"mm-root\"><div class=\"mm-brand\"><div class=\"mm-logo\">" + TE("main.game_name")
			+ "</div><div class=\"th-brand\">" + TE("main.tagline") + "</div></div>";
		t += Menu();
		t += "<div class=\"mm-side\">";
		t += RejoinCard();
		t += LobbyCard();
		t += LastCard();
		t += ProfileCard();
		// Retain direct access to both Extras pages as secondary actions.
		t += "<div class=\"mm-links\">";
		t += th.Btn("mm-credits", T("extras.credits"));
		t += th.Btn("mm-licence", T("extras.licence"));
		host.screen.On("mm-credits", [this] { host.Go("credits"); });
		host.screen.On("mm-licence", [this] { host.Go("licence"); });
		t += "</div><div class=\"mm-ver\" id=\"fe-ver\">" + Esc(Facts::BuildLine()) + "<br/>" + TE("main.stamp", One(Facts::GameVersion())) + "</div></div>"
			+ Theme::Layer() + "</div>";
		host.screen.Html(t);
		th.Apply();
		if (!th.focus.empty()) {
			if (auto* e = host.El(th.focus)) e->ScrollIntoView(false);
		}
	}
	// the questions of the menu, one after the other
	void Offer() {
		if (host.DialogOpen()) return;
		const auto after = [this] {
			Render();                         // in the look just chosen
			OfferTutorial();
		};
		if (!FirstRunDone(host) || !AskLook(host, after)) OfferTutorial();
	}
	// once, for a profile that finished the first run before the tutorial existed
	void OfferTutorial() {
		if (offered || !host.Recall("firstRunDone").Truthy() || host.Recall("tutorialOffered").Truthy()) return;
		offered = true;
		Dialog d;
		d.title = T("tut.menu.title");
		d.text = T("tut.menu.offer");
		d.buttons.push_back({.label = T("tut.menu.start"), .primary = true, .fn = [this] { StartTutorial(host); }});
		d.buttons.push_back({.label = T("tut.menu.later"), .cancel = true, .fn = [this] { host.Remember("tutorialOffered", Value("later")); }});
		d.buttons.push_back({.label = T("tut.menu.never"), .fn = [this] { host.Remember("tutorialOffered", Value(true)); }});
		host.Open(std::move(d));
	}

	Host& host;
	Theme th;
	GameFiles files;
	bool offered = false, armed = true;
	std::string race;                     // the card chosen in the Bulkhead menu
};

class Credits final: public Screen {
public:
	explicit Credits(Host& h): host(h) {}

	void Enter() override {
		std::string t = "<div class=\"th-screen th\" id=\"cr-root\"><div class=\"fe-page narrow\"><div class=\"fe-title\">" + TE("credits.title") + "</div><div class=\"fe-sub\">"
			+ TE("credits.game_name") + "</div><div class=\"dlg-list\">";
		for (const std::string key: {"head_game", "game", "head_engine", "engine", "engine_notice", "head_tools", "tools", "head_interface", "interface", "head_fonts", "fonts"}) {
			const auto text = T("credits." + key);
			t += key.starts_with("head_") ? Head(text) : "<div class=\"fe-note cr-line\">" + Esc(text) + "</div>";
		}
		t += "</div><div class=\"fe-foot\">" + Button("cr-back", T("credits.back"), "primary") + "</div></div></div>";
		host.screen.On("cr-back", [this] { host.Back(); });
		host.screen.Html(t);
	}
	bool Key(int key, bool) override {
		if (key != Key::ENTER) return false;
		host.Back();
		return true;
	}

private:
	Host& host;
};

// the extras page (26-024): the pages that need no art or sound, listed in one place; each button opens the page the main menu also reaches
class Extras final: public Screen {
public:
	explicit Extras(Host& h): host(h) {}

	void Enter() override {
		std::string t = "<div class=\"th-screen th\" id=\"ex-root\"><div class=\"fe-page narrow\"><div class=\"fe-title\">" + TE("extras.title") + "</div><div class=\"fe-sub\">"
			+ TE("extras.sub") + "</div><div class=\"dlg-list\">";
		for (const auto& e: PAGES) {
			t += "<div class=\"mm-item\">" + Button(e.id, T(std::string("extras.") + e.word), "wide") + "<div class=\"th-help mm-hint\">" + TE(std::string("extras.") + e.word + "_help") + "</div></div>";
			host.screen.On(e.id, [this, target = std::string(e.target)] { host.Go(target); });
		}
		t += "</div><div class=\"fe-foot\">" + Button("ex-back", T("extras.back"), "primary") + "</div></div></div>";
		host.screen.On("ex-back", [this] { host.Back(); });
		host.screen.Html(t);
	}
	bool Key(int key, bool) override {
		if (key != Key::ESC) return false;
		host.Back();
		return true;
	}

private:
	struct Page { const char* id; const char* word; const char* target; };
	static constexpr Page PAGES[] = {{"ex-credits", "credits", "credits"}, {"ex-licence", "licence", "licence"}};
	Host& host;
};

} // namespace

void StartTutorial(Host& host) {
	host.Remember("tutorialOffered", Value(true));
	const auto side = FirstSide(host);
	F::Config cfg;
	cfg.map = host.data.Catalog().MapName("Hollow Meadow 0.0.1");   // PLACEHOLDER (Q05): until the owner names a tutorial map
	cfg.options["tutorial"] = Value("1");
	cfg.options["start_resources"] = Value("medium");
	cfg.slots = {Army("me", side, 1), Army("ai", side, 1 + 1)};
	cfg.slots[1].name = T("tut.menu.opponent");
	F::ScriptStyle style;
	style.plain = {"tutorial"};
	style.ai = "NullAI";                  // the opponent never acts: this is a lesson
	style.aiVersion = "0.1";
	host.Restart("start", "app.starting_match", F::MatchScript::Text(cfg, Facts::Script(), style));
}

void StartShowcase(Host& host) {
	host.Restart("start", "app.starting_match", F::ShowcaseScript(host.data.Catalog(), FirstSide(host), Facts::Script()));
}

std::unique_ptr<Screen> MakeMain(Host& host) { return std::make_unique<Main>(host); }
std::unique_ptr<Screen> MakeCredits(Host& host) { return std::make_unique<Credits>(host); }
std::unique_ptr<Screen> MakeExtras(Host& host) { return std::make_unique<Extras>(host); }

} // namespace KT1::Front
