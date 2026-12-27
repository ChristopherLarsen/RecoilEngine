/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U02: the score board (code/LuaUI/Widgets/hud_score.lua). Step argument: the mode ("income", "net", "stored"), none when
// the panel keeps it. Event "setup": score shown, its five values, the sharing rule, the map's name and size, ranked, the
// observer row's heights (live, replay) and the slider's inset. Event "badges", (side, markup)...; "races", (side, name)...; "winners", teams "1,2".

#include "Game/Game.h"
#include "Game/KT1/Core/HudBanner/Messages.h"
#include "Game/KT1/Core/HudPanels/Pings.h"
#include "Game/KT1/Core/HudScore/Line.h"
#include "Game/KT1/Core/HudScore/Quick.h"
#include "Game/KT1/Core/HudSpecbar/Replay.h"
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"
#include "Game/KT1/Core/MatchOptions/MatchOptionsCore.h"
#include "Game/KT1/Draw/Common/DisplayListen.h"
#include "Game/KT1/Host/HudClockbarReads.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudScoreReads.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/UI/HudHost/HudDocument.h"
#include "Game/KT1/UI/SoundManager/Sounds.h"
#include "Sim/Misc/GlobalSynced.h"
#include "System/Log/ILog.h"
#include "lib/lua/include/LuaInclude.h"
#include "lib/lua/include/LuaUser.h"

#include <RmlUi/Core.h>
#include <cmath>
#include <cstdio>
#include <optional>
#include <set>
#include <string>

namespace KT1 {
namespace {

namespace Banner = Core::HudBanner;
namespace Score = Core::HudScore;
namespace M = HudMatch;

std::string GameId() {   // port 18-103: the match id as hex, "" before it is known
	if (game == nullptr) return {};
	static const char* hex = "0123456789abcdef";
	std::string s;
	bool any = false;
	for (const unsigned char c: game->gameID) { s += hex[c >> 4]; s += hex[c & 15]; any = any || c != 0; }
	return any ? s : std::string();
}
using Core::HudKit::Esc;
using HudKit::Class;
constexpr char NAME[] = "HudScore";
constexpr char OWNER[] = "data-kt1-hud-score";
constexpr float REFRESH = 0.5f;           // DESIGN: seconds, as the Lua

std::string Decimal(float value) {
	char buffer[64];
	spring_lua_format(value, "%.1f", buffer);
	return buffer;
}

std::string Whole(float value) {
	return std::to_string(static_cast<LUA_INTFRM_T>(value));
}

std::string Format(std::optional<float> value) {
	if (!value) return {};
	const float magnitude = std::abs(*value);
	// DESIGN: the existing scoreboard abbreviates these widths and rounds integer values as Lua did.
	if (magnitude >= 1.0e6f) return Decimal(*value / 1.0e6f) + "M";
	if (magnitude >= 1.0e4f) return Decimal(*value / 1.0e3f) + "k"; // DESIGN: hud_score abbreviation
	if (magnitude >= 100.0f) return Whole(std::floor(*value + 0.5f)); // DESIGN: hud_score whole number
	return Decimal(*value);
}

std::string Cell(std::string_view id, const std::string& team, const std::string& value) {
	return "<div class=\"" + std::string(id) + "\" id=\"" + std::string(id) + "-" + team + "\">" + value + "</div>";
}

std::string Colour(const HudScoreRow& row) { return Core::HudKit::Fmt("#%02x%02x%02x", row.color[0], row.color[1], row.color[2]); }

struct Look { int player = 0; Score::ScoreValues values{}; Score::Mode mode = Score::Mode::Income; bool score = false, observer = false, draw = false; std::optional<std::set<int>> winners; };
std::string Row(const HudScoreRow& row, const Look& look, const std::string& badge) {
	const auto team = std::to_string(row.team);
	const char* relation = row.team == look.player ? " me" : (row.ally ? " ally" : "");
	std::string html = std::string("<div class=\"sb-row") + relation + (row.dead ? " dead" : "") + "\" id=\"sb-t" + team
		+ "\">" + Score::RowMarks(row.dead, Colour(row), team, badge);
	html += Cell("sb-name", team, Esc(row.name));   // PARITY score.lua:661-670: a beaten army has the skull, no words
	// Keep the hit targets alive while figures update, including hover-to-storage.
	for (const char* id: {"sb-score", "sb-r1", "sb-r2", "sb-u"}) html += Cell(id, team, "");
	if (look.observer) {
		html += "<div class=\"sb-stat-label sb-kills\">Kills</div>";
		html += Cell("sb-k", team, "");
		html += "<div class=\"sb-stat-label\">Losses</div>";
		html += Cell("sb-l", team, "");
		html += Cell("sb-res", team, std::string(Score::Outcome(look.winners.has_value(), look.draw,
			look.winners && look.winners->contains(row.team), row.dead)));
	}
	return html + "</div>";
}

// the Bulkhead look's list: the same cells, with the race after the name
std::string ListRow(const HudScoreRow& row, const Look& look, const std::string& race) {
	const auto team = std::to_string(row.team);
	std::string html = std::string("<div class=\"sb-row") + (row.team == look.player ? " me" : "") + (row.dead ? " dead" : "") + "\" id=\"sb-t" + team
		+ "\"><div class=\"sb-swatch\" style=\"background-color: " + Colour(row) + ";\"></div>";
	html += Cell("sb-name", team, Esc(row.name) + "<span class=\"sb-race\">" + Esc(race) + "</span>");
	for (const char* id: {"sb-score", "sb-r1", "sb-r2", "sb-u"}) html += Cell(id, team, "");
	return html + "</div>";
}

void Figures(const HudScoreRow& row, const Look& look) {
	const auto team = std::to_string(row.team);
	const auto score = Score::Score(row.stats, row.totals, look.values);
	if (!Bulkhead() || look.observer) HudKit::Text("sb-score-" + team, Format(score));
	else HudKit::Text("sb-score-" + team, row.dead ? Esc(HudData::T("hud.score.defeated")) : score ? Score::InThousands(*score) : std::string());
	HudKit::Text("sb-r1-" + team, Format(Score::Figure(row.resources[0], look.mode)));
	HudKit::Text("sb-r2-" + team, Format(Score::Figure(row.resources[1], look.mode)));
	char count[64] = {};
	if (row.count) lua_number2str(count, *row.count);
	HudKit::Text("sb-u-" + team, count);
	if (!look.observer) return;
	HudKit::Text("sb-k-" + team, row.stats ? std::to_string(row.stats->unitsKilled) : "");
	HudKit::Text("sb-l-" + team, row.stats ? std::to_string(row.stats->unitsDied) : "");
}

bool HoverResources() {
	for (auto* e = HudKit::Hover(); e != nullptr; e = e->GetParentNode())
		if (e->IsClassSet("sb-r1") || e->IsClassSet("sb-r2")) return true;
	return false;
}

std::string Dp(float v) { return std::to_string(static_cast<int>(v)) + "dp"; }

class HudScore final: public HudKit::Panel {
public:
	HudScore(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_score.lua (score board)")) {}

	void Start() override {
		DisplaySink::Listen<Core::Relations::TeamRecalled>([this](const Core::Relations::TeamRecalled& m) { recalled.insert(m.team); });
	}

protected:
	HudKit::Entry Doors() const override {
		return {-35, {   // DESIGN: the widget's layer
			{"step", "", "", {"hudOverlays.Relation"}},
			{"api", "hudScore.Refresh", "redraw"},
			{"api", "hudScore.Mode", "mode"},
			{"api", "hudScore.CycleMode", "cycle"},
			{"api", "hudScore.Open", "openboard"},
			{"api", "hudScore.Flash", "flash"},
			{"api", "hudScore.Details", "details"},   // UI27: there on an engine with the skull and the match line's size
			{"action", "score", "toggle"},
			{"on", "options", "options"},
			{"callin", "GameOver", "ended"},
			{"callin", "PlayerRemoved", "departed"},
			{"callin", "PlayerChanged", "viewchanged"},
			{"take", "score"},
			{"start", "", "start"},
			{"shutdown", "clock 1", ""},
		}};
	}
	void Attach() override {
		OnClick("sb-spec", [this] {
			if (!M::Spectating()) return;
			Watch(M::FullView() ? M::MyTeam() : -1);
			M::ClearSelection();
			since = REFRESH;
		});
		OnClick("sb-mode", [this] {
			if (own) Cycle();
			else Call("WG.hudScore.CycleMode");
		});
		OnClick("sb-obs-head", [this] {
			if (!M::Spectating()) return;
			Watch(-1);
			M::ClearSelection();
			since = REFRESH;
		});
		OnClick("sc-score", [this] { Toggle(); });
	}
	void Taken() override {
		lastMarkup.reset();
		board.reset();
		since = REFRESH;
		if (auto* rows = HudKit::El("sb-rows")) rows->SetAttribute(OWNER, true);
	}
	void Released() override {
		if (auto* rows = HudKit::El("sb-rows")) rows->RemoveAttribute(OWNER);
	}

	void Update(float dt) override {
		Flashes();
		if (Bulkhead()) Board();
		const bool relationArg = std::holds_alternative<bool>(Arg(0));
		originalColours = relationArg && ArgBool(0) && ProfileIs("relcol_score", false);
		PortLeavesTest();
		own = ArgNil(0) || relationArg;   // relation flag, or the legacy mode string
		const auto text = own ? modeText : ArgString(0);
		const auto selected = text == "stored" ? Score::Mode::Stored : text == "net" ? Score::Mode::Net : Score::Mode::Income;
		const auto now = Score::DisplayMode(selected, selected != Score::Mode::Stored && HoverResources());
		since = now == look.mode ? since + dt : REFRESH;
		look.mode = now;
		modeText = text;
		if (since < REFRESH) return;
		if (Visible() || Bulkhead()) return Refresh();
		// Match alerts stay active when the board is closed.
		since = 0.0f;
		if (const auto clock = ReadHudClockbar(L, false)) NoRush(clock->frozenSeconds.value_or(clock->seconds));
		auto armies = M::Armies();
		std::erase_if(armies, [](const auto& army) { return army.gaia; });
		Defeats(armies);
	}

	// test only (mod option kt1_portleavestest "18-104"): an enemy's score is read live with the score option on and
	// withheld with it off (own and allies' too) until the game ends; each row carries a score cell
	void PortLeavesTest() {
		if (testDone) return;
		const auto v = M::ModOption("kt1_portleavestest");
		if (v != "1" && v != "18-104") { testDone = true; return; }
		if (gs->frameNum <= 0) return;
		testDone = true;
		const auto on = ReadHudScore(L, Score::Mode::Income, true, false), off = ReadHudScore(L, Score::Mode::Income, false, false);
		bool ok = on && off && on->rows.size() == off->rows.size(), enemy = false;
		for (size_t i = 0; ok && i < on->rows.size(); ++i) {
			const auto &a = on->rows[i], &b = off->rows[i];
			enemy = enemy || !a.ally;
			ok = a.stats.has_value() && (game->IsGameOver() ? b.stats.has_value() : !b.stats.has_value())
				&& (a.ally || (!a.count && !a.resources[0].store && !a.resources[1].store))
				&& (b.ally || (!b.count && !b.resources[0].store && !b.resources[1].store))
				&& Row(a, look, "").find("sb-score-" + std::to_string(a.team)) != std::string::npos;
		}
		LOG("[PL18] 18-104 scoreboard enemy scores %s", ok && enemy ? "ok" : "FAIL");
	}
	bool testDone = false;

	int Event(const std::string& name) override {
		if (name == "setup") Setup();
		else if (name == "badges") {
			for (int at = 0; !ArgNil(at); at += 2) badges[ArgString(at)] = ArgString(at + 1);   // DESIGN: pairs
		} else if (name == "races") {
			for (int at = 0; !ArgNil(at); at += 2) races[ArgString(at)] = ArgString(at + 1);   // DESIGN: pairs
		} else if (name == "winners") Winners(ArgString(0));
		else if (name == "viewchanged") since = REFRESH;
		else if (name == "departed") {
			const auto player = M::Player(static_cast<int>(ArgNumber(0, -1)));
			if (player && !player->spectator && !player->name.empty())
				Call("WG.hudAlerts.Raise", {"left_" + std::to_string(player->id), std::string("match"), player->name + " left the game", std::string("caution")});
		}
		else if (name == "flash") flashes[static_cast<int>(ArgNumber(0))] = HudKit::Now();
		else if (name == "toggle") Toggle();
		else if (name == "redraw") Refresh();
		else if (name == "cycle") Cycle();
		else if (name == "mode") {
			lua_pushstring(L, modeText.c_str());
			return 1;
		} else if (name == "openboard") Open(ArgBool(0));
		else if (name == "details") {
			lua_pushboolean(L, true);
			return 1;
		}
		else if (name == "options" || name == "start") {
			if (name == "start") Command("clock 0");   // the score board's clock replaces the engine clock
			if (Bulkhead()) board.reset();
			else Show("score", M::Replay() || !ProfileIs("scoreopen", false));
		} else if (name == "ended") {              // the winning allied teams
			look.winners.emplace();
			for (int i = 0; !ArgNil(i); ++i)
				for (const auto& army: M::Armies()) if (army.allyTeam == static_cast<int>(ArgNumber(i))) look.winners->insert(army.team);
			since = REFRESH;
			AnnounceEnd();
		} else if (name == "refresh") {
			const auto text = ArgString(0);
			look.mode = text == "stored" ? Score::Mode::Stored : text == "net" ? Score::Mode::Net : Score::Mode::Income;
			modeText = text;
			Refresh();
		}
		return 0;
	}

private:
	void Flashes() {   // PARITY: a pinging army's row blinks (Core::HudPanels::ScoreFlashOn)
		const float now = HudKit::Now();
		for (auto it = flashes.begin(); it != flashes.end();) {
			const float age = now - it->second;
			if (auto* row = HudKit::El("sb-t" + std::to_string(it->first))) row->SetClass("ping", Core::HudPanels::ScoreFlashOn(age));
			if (auto* mark = HudKit::El("sm-" + std::to_string(it->first))) mark->SetClass("away", Core::HudPanels::ScoreFlashOn(age));
			it = age >= Core::HudPanels::SCORE_FLASH_S ? flashes.erase(it) : std::next(it);
		}
	}
	std::map<int, float> flashes;
	bool Visible() const {
		const auto* e = HudKit::El("score");
		return !hidden && e != nullptr && !e->IsClassSet("hidden");
	}
	void Toggle() {
		if (hidden) return;
		Open(Bulkhead() ? !Kept() : !Visible());
	}
	// The Bulkhead look: the line is always there. The list opens while the mouse is on it, and the Score button keeps it open; one who
	// watches has the board, open as in the other look.
	static bool Watching() { return M::Spectating() || M::Replay(); }
	static const char* KeptKey() { return Bulkhead() && !Watching() ? "scorekept" : "scoreopen"; }
	bool Kept() const { return Watching() ? M::Replay() || !ProfileIs("scoreopen", false) : ProfileIs("scorekept", true); }
	bool Hovers() const {
		if (hidden) return false;
		for (auto* e = HudKit::Hover(); e != nullptr; e = e->GetParentNode())
			if (e->GetId() == "sc-line" || (e->GetId() == "score" && board.value_or(false))) return true;
		return false;
	}
	void Board() {
		const bool kept = Kept(), on = kept || (!Watching() && Hovers());
		Class("score", "list", !Watching());
		Class("score", "full", kept && !Watching());
		Class("sc-score", "on", kept);
		Class("pan-score", "open", on);
		if (board == on) return;
		board = on;
		since = REFRESH;
		Class("score", "hidden", !on);
	}
	void Line(const HudScoreView& view) {
		std::vector<Score::Mark> marks;
		std::map<int, std::string> colours;
		const int side = [&] { for (const auto& row: view.rows) if (row.team == look.player) return row.allyTeam; return -1; }();
		for (const auto& row: view.rows) {
			marks.push_back({row.team, row.allyTeam, row.dead, Score::Score(row.stats, row.totals, look.values)});
			colours[row.team] = Colour(row);
		}
		std::sort(marks.begin(), marks.end(), [&](const auto& a, const auto& b) { return Score::MarkBefore(a, b, look.player, side); });
		const auto starts = Score::TeamStarts(marks);
		const int teams = 1 + static_cast<int>(std::count(starts.begin(), starts.end(), true));

		std::string place;
		if (const auto at = Score::PlaceOf(marks, look.player)) {
			constexpr int NAMED = 3;             // DESIGN: 1st, 2nd and 3rd have endings of their own
			place = *at <= NAMED ? HudData::T("hud.score.place" + std::to_string(*at)) : HudData::T("hud.score.place", {{"n", std::to_string(*at)}});
		}
		for (const auto& m: marks) if (m.team == look.player && m.dead && !look.observer) place = HudData::T("hud.score.out");
		HudKit::Text("sc-place", Esc(place));

		constexpr float SMALL = 1500.0f, WIDE = 308.0f, SLIM = 244.0f, ROUND = 2.0f * 15.0f, PLACE = 50.0f, CLOCK = 76.0f;   // DESIGN (the mock-up), dp
		const bool small = HudKit::ViewSize().width < SMALL * HudKit::DpRatio();
		const auto size = Score::FitMarks(static_cast<int>(marks.size()), teams, (small ? SLIM : WIDE) - ROUND - (place.empty() ? 0.0f : PLACE) - (truceClock.left > 0 ? CLOCK : 0.0f), small);
		std::string rml;
		for (size_t i = 0; i < marks.size(); ++i) {
			const int before = i == 0 ? 0 : size.gap + (starts[i] ? size.apart : 0);
			const auto& colour = colours[marks[i].team];
			rml += Core::HudKit::Fmt("<div class=\"sm%s\" id=\"sm-%d\" style=\"width: %ddp; margin-left: %ddp; %s: %s;\"></div>", marks[i].dead ? " out" : "", marks[i].team, size.width, before,
				marks[i].dead ? "border-color" : "background-color", colour.c_str());
		}
		HudKit::Text("sc-marks", rml);
	}
	std::optional<bool> board;            // the list as last shown
	void Open(bool on) {
		since = REFRESH;
		SetProfile(KeptKey(), on);
		Call("WG.hud.SaveProfile");
		if (!Bulkhead()) Show("score", on);
	}

	void Cycle() {
		modeText = modeText == "income" ? "net" : modeText == "net" ? "stored" : "income";
		since = REFRESH;
	}

	void Setup() {
		look.score = ArgBool(0);
		look.values = {ArgNumber(1), ArgNumber(2), ArgNumber(3), ArgNumber(4), ArgNumber(5)};   // DESIGN: argument places
		gift = ArgString(6);              // DESIGN: argument place
		map = ArgString(7);               // DESIGN: argument place
		sizeX = ArgNumber(8);             // DESIGN: argument place
		sizeZ = ArgNumber(9);             // DESIGN: argument place
		ranked = ArgBool(10);             // DESIGN: argument place
		rowLive = ArgNumber(11);          // DESIGN: argument place
		rowReplay = ArgNumber(12);        // DESIGN: argument place
		inset = ArgNumber(13);            // DESIGN: argument place
		obsSeen = obsSeen || ArgBool(14); // DESIGN: argument place
		lastMarkup.reset();
		since = REFRESH;
	}
	void Winners(const std::string& teams) {
		look.winners.emplace();
		for (size_t at = 0; at < teams.size();) {
			const auto end = std::min(teams.find(',', at), teams.size());
			look.winners->insert(std::atoi(teams.substr(at, end - at).c_str()));
			at = end + 1;
		}
	}

	void Refresh() {
		since = 0.0f;
		const auto clock = ReadHudClockbar(L, false);
		look.observer = M::Spectating() || M::Replay();
		const auto view = ReadHudScore(L, look.mode, look.score, look.observer, originalColours);
		if (!view || !clock) return;
		const bool full = look.observer && M::FullView();
		look.player = full ? -1 : view->playerTeam;
		look.draw = look.winners && (look.winners->empty() || M::String(M::GameParam("mch_end_how")) == "draw");
		NoRush(clock->frozenSeconds.value_or(clock->seconds));
		Defeats(view->rows);
		// Only older layouts without the central clock need a second speed readout.
		if (!CentralClock()) HudKit::Text("sb-speed", "speed " + Decimal(M::WantedSpeed()) + " / " + Decimal(M::ActualSpeed()));
		HudKit::Text("sb-units", full ? "" : "units " + Whole(view->count) + (view->cap && *view->cap >= 0 ? " / " + Whole(*view->cap) : ""));
		Attribute("sb-units", "tip", "Unit count and unit cap for the viewed army");
		const auto fall = M::ModOption("share_on_defeat");   // port 18-103: what happens to a defeated army's units
		const auto id = GameId();
		// PARITY: lua.nx2 lua/ui/game/score.lua:533-536, 750-764: the playable area's size, as it is now
		const auto& play = Core::TerrainTypes::PathBounds();
		const auto match = Score::MatchLine(fall, map, play.bounded ? play.x1 - play.x0 : sizeX, play.bounded ? play.z1 - play.z0 : sizeZ);
		HudKit::Text("sb-match", Esc(match));
		// The line may be cut short; the tooltip has it whole, with the other rules, ranking and the full replay id.
		Attribute("sb-match", "tip", (match + "  " + Score::MatchDetail(gift, fall, ranked) + (id.empty() ? std::string() : "  replay id " + id)).c_str());
		ObserverRow();
		std::string markup;
		if (Bulkhead()) Line(*view);
		if (Bulkhead() && !look.observer) markup = List(*view);
		else for (const auto& row: view->rows) markup += Row(row, look, badges[row.side]);
		if (lastMarkup != markup) {
			if (auto* rows = HudKit::El("sb-rows")) rows->SetInnerRML(markup);
			lastMarkup = std::move(markup);
			for (const auto& row: view->rows) Wire(row);
		}
		for (const auto& row: view->rows) Figures(row, look);
		Class("sb-spec", "hidden", !M::Spectating());
		HudKit::Text("sb-spec", std::string("Full view: ") + (M::FullView() ? "on" : "off"));
		HudKit::Text("sb-mode", "Material / Power: " + (look.mode == Score::Mode::Stored ? std::string("stored") : modeText));
	}

	std::string List(const HudScoreView& view) {   // in the order of the marks, a line between two teams
		auto rows = view.rows;
		const auto mark = [](const HudScoreRow& row) { return Score::Mark{row.team, row.allyTeam, row.dead, {}}; };
		int side = -1;
		for (const auto& row: rows) if (row.team == look.player) side = row.allyTeam;
		std::sort(rows.begin(), rows.end(), [&](const auto& a, const auto& b) { return Score::MarkBefore(mark(a), mark(b), look.player, side); });
		std::vector<Score::Mark> marks;
		for (const auto& row: rows) marks.push_back(mark(row));
		const auto starts = Score::TeamStarts(marks);
		std::string out;
		for (size_t i = 0; i < rows.size(); ++i) {
			if (starts[i]) out += "<div class=\"sb-apart\"></div>";
			out += ListRow(rows[i], look, races[rows[i].side]);
		}
		return out;
	}

	// leaf 18-101: an army that falls is announced once; armies already down when the board opens are not
	// atEnd: the match is over, so the news comes with the end card (UI-SCAN PNG-037)
	template <class Rows> void Defeats(const Rows& rows, bool atEnd = false) {
		if (!M::Spectating() && !M::Replay()) played = M::OwnTeam();
		std::set<int> down;
		for (const auto& row: rows) {
			if (!row.dead) continue;
			down.insert(row.team);
			// after the end only its own flush speaks: a late defeat must not cover the end's banner
			if (!fallen || fallen->contains(row.team) || (look.winners && !atEnd)) continue;
			const bool mine = row.team == played;
			ownDefeatTold = ownDefeatTold || mine;
			Announce("defeat_" + std::to_string(row.team), Banner::Defeat(row.name, row.team, mine, recalled.contains(row.team), atEnd));
		}
		fallen = std::move(down);
	}
	void Announce(const std::string& kind, const Banner::Request& request) {
		Call("WG.hudAlerts.Announce", {kind, request.title, request.text, request.goal, request.result});
	}
	// the match's end: what fell since the last look first, so the end's own banner is the one left standing
	void AnnounceEnd() {
		auto armies = M::Armies();
		std::erase_if(armies, [](const auto& army) { return army.gaia; });
		Defeats(armies, true);
		Banner::Ending end;
		end.army = played;
		end.played = played >= 0;
		end.replay = M::Replay();
		end.draw = look.winners->empty() || M::String(M::GameParam("mch_end_how")) == "draw";
		end.defeatTold = ownDefeatTold;
		for (const auto& army: armies) {
			if (!look.winners->contains(army.team)) continue;
			end.won = end.won || army.team == played;
			if (!army.dead) end.winners.push_back({army.team, army.name});
		}
		Announce("match_end", Banner::End(end));
	}

	// UI-365 / UI-331 (18-174): count down the active opening restrictions even with the board closed.
	static bool CentralClock() {
		auto* bar = HudKit::El("clockbar");
		return bar && bar->GetOffsetHeight() > 0.0f;
	}

	void NoRush(float elapsed) {
		const float minutes = M::Float(M::GameParam("mch_protect_time"), 0.0f);
		auto truce = M::ModOption("truce");
		if (truce.empty()) truce = M::ModOption("opt_truce");
		// Match the simulation's whole-value parse. A token such as "10s"
		// must not advertise a truce that the match rejected.
		Core::DetMath::LuaNumber seconds = 0;
		if (!Core::MatchOptions::LuaToNumber(truce, seconds)) seconds = 0;
		const auto duration = Score::NoRushSeconds(minutes, seconds);
		const bool ended = truceClock.Update(duration, elapsed);
		const int left = truceClock.left;
		Class("sb-clock", "norush", left > 0);
		if (left > 0) {
			HudKit::Text("sb-clock", Core::HudKit::Fmt("%d:%02d:%02d", left / 3600, left / 60 % 60, left % 60));
			Attribute("sb-clock", "tip", "No-rush period: time left");
			return;
		}
		if (!CentralClock()) HudKit::Text("sb-clock", Core::HudKit::Clock(static_cast<int>(std::floor(elapsed))));
		Attribute("sb-clock", "tip", "Game time");
		if (!ended) return;
		// PARITY: lua.nx2 lua/ui/game/score.lua:627-637: the banner grows out of the clock
		Announce("norush_end", {"No-rush period over", "", CentralClock() ? "cb-clock" : "sb-clock", false});
		if (Sounds::Current() != nullptr) Sounds::Current()->Warn("norush_end");   // PLACEHOLDER (row 23-023): placeholder tone alert_norush_end until a voice line exists
	}
	void Attribute(const char* id, const char* key, const char* text) {
		auto* e = HudKit::El(id);
		if (e != nullptr && e->GetAttribute<Rml::String>(key, {}) != text) e->SetAttribute(key, Rml::String(text));
	}

	void ObserverRow() {
		const bool observer = look.observer;
		Class("score", "observer", observer);
		Class("rcol", "observer", observer);
		// Leave space for the five idle groups above the unit card at large UI scales.
		constexpr float COMPACT = 800.0f, TALL = 1080.0f;   // DESIGN: layout C, dp
		const float height = HudKit::ViewSize().height, dp = HudKit::DpRatio();
		Class("score", "compact", !observer && height < COMPACT * dp);
		Class("rcol", "tall", height >= TALL * dp);
		obsSeen = obsSeen || observer;
		Class("sb-obs", "hidden", !obsSeen);
		const auto row = Score::ObserverLineOf(M::Replay(), rowLive, rowReplay);
		if (auto* e = HudKit::El("sb-obs")) HudKit::Style(*e, "height", Dp(row.height));
		if (auto* e = HudKit::El("sv-sl")) HudKit::Style(*e, "right", Dp(inset));
		if (auto* e = HudKit::El("sv-sl-read")) HudKit::Style(*e, "width", Dp(inset));
		Class("sv-sl", "hidden", !row.slider);
		Class("sv-sl-read", "hidden", !row.slider);
		Class("sb-obs", "me", observer && M::FullView());
	}

	void Wire(const HudScoreRow& row) {
		const auto team = std::to_string(row.team);
		Attribute(("sb-name-" + team).c_str(), "tip", row.name.c_str());
		OnClick("sb-t" + team, [this, id = row.team] { View(id); });
		if (!row.ally || row.dead || look.observer) return;
		for (const auto& [cell, prefix]: {std::pair{Score::Cell::Material, "sb-r1-"}, {Score::Cell::Power, "sb-r2-"}, {Score::Cell::Units, "sb-u-"}}) {
			if (cell == Score::Cell::Units && row.team == M::OwnTeam()) continue;
			const char* tip = cell == Score::Cell::Units ? "Shift-click to give selected units. Ctrl-click to request an engineer."
				: row.team == M::OwnTeam() ? "Shift-click to offer this resource. Ctrl-click to request it."
				: "Shift-click to give this resource. Ctrl-click to request it.";
			Attribute((prefix + team).c_str(), "tip", tip);
			OnClick(prefix + team, [this, id = row.team, cell] {
				figureClick = true;       // a figure's click is not the row's
				Quick(id, cell);
			});
		}
	}
	// observers: a click on a row views that army; a live player only with cheats (UI-371), or an ally's they command
	static void Watch(int target) {        // an observer's view picked by hand (Core/HudSpecbar/Replay.h)
		Core::HudSpecbar::ObserverView().Picked();
		for (const auto& command: Core::HudSpecbar::ViewCommands(target)) Command(command);
	}
	void View(int team) {
		const auto keys = HudUnits::Keys();
		if (std::exchange(figureClick, false) || keys.ctrl || keys.shift) return;
		if (M::MayFocus(team)) {   // PARITY: lua/ui/game/score.lua:398-400; before the rest: a beaten player may too
			M::Focus(team);
			since = REFRESH;
			return;
		}
		const bool spectating = M::Spectating();
		if (!spectating && !M::Cheating()) return;
		if (spectating) Watch(team);
		else Command("team " + std::to_string(team));
		M::ClearSelection();
		since = REFRESH;
	}
	void Quick(int team, Score::Cell cell) {
		const int me = M::OwnTeam();
		const auto keys = HudUnits::Keys();
		const bool observer = M::Spectating() || M::Replay();
		const auto other = M::Army(team);
		if (!other || other->dead || other->gaia) return;
		const auto action = Score::Quick(cell, keys.ctrl, keys.shift, observer, team == me, other->mutual);
		switch (action) {
			case Score::Act::None: break;
			case Score::Act::Give: {
				const auto view = ReadHudScore(L, Score::Mode::Net, false, false);
				if (!view) return;
				float stored = 0.0f, free = 0.0f;
				for (const auto& row: view->rows) {
					const auto& res = row.resources[cell == Score::Cell::Material ? 0 : 1];
					if (!res.store) continue;
					if (row.team == me) stored = *res.store;
					if (row.team == team) free = res.capacity - *res.store;
				}
				const float share = Score::GiftShare(stored, free);
				if (share <= 0.0f) return;
				RulesMsg("mch:giveres:" + std::to_string(team) + (cell == Score::Cell::Material ? ":metal:" : ":energy:") + HudKit::Number(share, "%.12f"));
				since = REFRESH;
				break;
			}
			case Score::Act::OfferResource:
			case Score::Act::AskResource:
			case Score::Act::AskEngineer:
				Command("say a:" + Score::Request(cell, action == Score::Act::OfferResource, team == me ? std::string() : other->name));
				break;
			case Score::Act::GiveUnits: {
				// UI-326: Shift is the shortcut here. The diplomacy panel interprets
				// it as a delayed transfer, which would also exclude factories.
				std::string list;
				for (const int unit: M::Selection()) {
					const auto* def = HudUnits::Of(L, unit);
					if (def == nullptr || def->CommandUnit() || HudUnits::TeamOf(unit) != me) continue;
					list += (list.empty() ? "" : ",") + std::to_string(unit);
				}
				if (!list.empty()) RulesMsg("mch:giveunits:" + std::to_string(team) + ":" + list);
				since = REFRESH;
				break;
			}
		}
	}

	Look look;
	std::string modeText = "income", gift = "all", map;
	float sizeX = 0.0f, sizeZ = 0.0f, rowLive = 0.0f, rowReplay = 0.0f, inset = 0.0f;
	bool ranked = false, own = false, obsSeen = false, figureClick = false;
	std::map<std::string, std::string> badges, races;
	bool originalColours = false;
	std::optional<std::string> lastMarkup;
	float since = REFRESH;
	std::optional<std::set<int>> fallen;         // leaf 18-101: the armies down at the last look
	std::set<int> recalled;                      // armies that left by a recall
	int played = -1;                             // the army I commanded, still known once I only watch
	bool ownDefeatTold = false;
	Score::TruceClock truceClock;
};

} // namespace

KT1_REGISTER_SYSTEM(HudScore, 8002, HudScore)

} // namespace KT1
