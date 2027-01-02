/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the start scripts it restarts the engine with (code/LuaUI/frontend/lib/launch.lua). No engine include.

#ifndef KT1_CORE_FRONT_SCRIPT_H
#define KT1_CORE_FRONT_SCRIPT_H

#include "Launch.h"

#include <algorithm>
#include <cctype>
#include <optional>

namespace KT1::Core::Front {

// AI-009: room level to setting. Random and adaptive resolve to configured styles at AI setup.
struct AiLevel { const char* room; const char* setting; };
inline constexpr AiLevel AI_LEVELS[] = {{"low", "level_low"}, {"hard", "level_hard"}, {"mixed", "style_mixed"},
	{"early_attack", "style_early_attack"}, {"defensive", "style_defensive"}, {"tech", "style_tech"},
	{"random", "level_random"}, {"adaptive", "level_adaptive"}};

// what a script takes from the running game
struct ScriptFacts {
	std::string game;                                // "<name> <version>"
	std::map<std::string, std::string> options;      // the mod options
	std::vector<std::string> switches;               // the start script lines of the KT1 switches
	bool Has(const std::string& key) const { return options.contains(key); }
	std::string Get(const std::string& key) const {
		const auto o = options.find(key);
		return o == options.end() ? std::string() : o->second;
	}
};

// A menu restart needs the same explicit defaults as a fresh launch (including kt1_intel).
// Only the HUD selectors carry over to the menu. A match restart also keeps rule overrides.
inline std::vector<std::string> SwitchLines(const std::map<std::string, std::string>& defaults, const std::map<std::string, std::string>& options,
		bool returningToMenu) {
	std::map<std::string, std::string> out;
	const auto given = [&options](const std::string& key) {
		const auto o = options.find(key);
		return o == options.end() ? std::string() : o->second;
	};
	for (const auto& [key, def]: defaults) out[key] = returningToMenu || given(key).empty() ? def : given(key);
	for (const char* key: {"kt1_hudquick", "kt1_hudrangefilters"}) if (given(key) == "0" || given(key) == "1") out[key] = given(key);
	std::vector<std::string> lines;
	for (const auto& [key, value]: out) lines.push_back("\t\t" + key + "=" + value + ";");
	return lines;
}

class ScriptText {
public:
	void Open(const std::string& name) {
		Line("[" + name + "]");
		Line("{");
		indent += '\t';
	}
	void Close() {
		indent.pop_back();
		Line("}");
	}
	void Set(const std::string& key, const std::string& value) {
		std::string safe;                      // what ends a value or a line begins no new key (a name or port from another PC)
		for (const char c: value) if (c != ';' && static_cast<unsigned char>(c) >= ' ') safe += c;
		Line(key + "=" + safe + ";");
	}
	void Set(const std::string& key, const char* value) { Set(key, std::string(value)); }
	void Set(const std::string& key, int value) { Set(key, std::to_string(value)); }
	void Raw(const std::string& line) { text += line + "\n"; }
	const std::string& Text() const { return text; }

private:
	void Line(const std::string& line) { Raw(indent + line); }
	std::string text, indent;
};

struct ScriptStyle {
	std::set<std::string> plain;       // options under their plain names (the tutorial's and the showcase's own)
	std::string ai = "KardashevAI";    // the opponents' AI
	std::string aiVersion;
	bool observe = false;             // the local slot is hosted by a passive AI in Showcase
};

// The script that starts the running match again: its own setup, whatever was started last (restart-loaded-match). Nothing: it may not.
// 18-047: only skirmishes can restart directly; a lobby's script would reopen its network listener, and a disconnect or defeat can
// leave one active player in a lobby's match. A loaded game's script comes from the engine's own printer (keys in lower case, each
// section and value on a line of its own) and may name the save it came from: a restart begins at the start, not at the save.
inline std::optional<std::string> RestartScript(const std::string& setup, bool replay, std::size_t players) {
	if (replay || players != 1) return std::nullopt;
	std::string out;
	int depth = 0, humans = 0;
	bool local = false;
	for (size_t at = 0; at < setup.size();) {
		const size_t end = std::min(setup.find('\n', at), setup.size());
		const std::string line = setup.substr(at, end - at);
		at = end + 1;
		std::string text;                  // without blanks, in lower case
		for (const char c: line) if (!std::isspace(static_cast<unsigned char>(c))) text += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		if (text.starts_with("[player")) ++humans;
		if (depth == 1) {
			if (text.starts_with("savefile=")) continue;
			if (text.starts_with("demofile=")) return std::nullopt;
			if (text.starts_with("hostport=")) local = text == "hostport=0;";
		}
		depth += static_cast<int>(std::count(line.begin(), line.end(), '{') - std::count(line.begin(), line.end(), '}'));
		out += line + "\n";
	}
	if (!local || humans != 1) return std::nullopt;
	return out;
}

class MatchScript {
public:
	static std::string Text(const Config& cfg, const ScriptFacts& facts, const ScriptStyle& style = {}) { return MatchScript(cfg, facts, style).Make(); }

private:
	MatchScript(const Config& c, const ScriptFacts& f, const ScriptStyle& s): cfg(c), facts(f), style(s), list(Occupied(c)),
		plan(PlanTeams(list, c.Option("army_control") == "common")), me(LocalName(c, list)), watching(c.watch || s.observe) {}

	// a room's own observer is the one without a password
	static std::string LocalName(const Config& c, const std::vector<Army>& list) {
		if (c.watch) {
			for (const auto& s: c.slots) if (s.kind == "observer" && s.password.empty() && !s.name.empty()) return s.name;
			return "Observer";
		}
		return list.empty() || list[0].s->name.empty() ? "Owner" : list[0].s->name;
	}

	std::string Make() {
		t.Open("GAME");
		t.Set("GameType", facts.game);
		t.Set("MapName", cfg.map);
		t.Set("IsHost", 1);
		t.Set("HostIP", cfg.port != 0 ? "0.0.0.0" : "127.0.0.1");   // a lobby game listens on every address
		t.Set("HostPort", cfg.port);
		if (const int seed = Value(facts.Get("rng_seed")).Int(-1); seed >= 0) t.Set("FixedRNGSeed", seed);
		t.Set("MyPlayerName", me);
		t.Set("StartPosType", 0);
		t.Set("GameStartDelay", 0);      // owner 2026-11-13: no match-start countdown (the drop pod is the timer)
		Options();
		if (!cfg.mapOptions.empty()) {
			t.Open("MAPOPTIONS");
			for (const auto& [key, value]: cfg.mapOptions) t.Set(key, value.Text());
			t.Close();
		}
		Players();
		Ais();
		Teams();
		t.Close();
		return t.Text();
	}
	static bool Wired(const std::string& key) {        // read by the match under its plain name; the rest goes on as opt_<key>
		static const std::set<std::string> keys = {"m1_victory", "start_base", "arrival_full", "unit_cap", "start_resources", "restrictions", "surplus",
			"teams_locked", "truce", "fog", "random_starts", "game_speed", "speed_host_only", "pause", "army_control", "gift_units",
			"share_on_defeat", "unit_cap_share", "start_mode", "start_spots", "restrict_categories", "restrict_units", "restrict_presets", "restrict_codes", "data", "score"};
		return keys.contains(key);
	}
	static std::string LevelOf(const std::string& level) {
		for (const auto& l: AI_LEVELS) if (level == l.room) return l.setting;
		return {};
	}
	void Options() {
		std::vector<std::string> cheat, levels;
		for (size_t i = 0; i < list.size(); ++i) {
			const auto& s = *list[i].s;
			if (s.kind == "ai" && s.difficulty == "cheating") cheat.push_back(std::to_string(plan.teamOf[i]));
			if (s.kind == "ai" && !LevelOf(s.level).empty()) levels.push_back(std::to_string(plan.teamOf[i]) + ":" + LevelOf(s.level));
		}
		t.Open("MODOPTIONS");
		for (const auto& [key, value]: cfg.options) t.Set((Wired(key) || style.plain.contains(key) ? "" : "opt_") + key, value.Text());
		t.Set("host_name", me);          // speed_host_only (MCH-007) lets this player alone change the speed
		if (!cheat.empty()) t.Set("ai_cheat_teams", Join(cheat));
		if (const auto further = Further(); !further.empty()) t.Set("common_players", Join(further));
		if (facts.Has("ai_levels")) levels.push_back(facts.Get("ai_levels"));   // a dev launch's own list comes last and wins
		if (!levels.empty()) t.Set("ai_levels", Join(levels));
		for (const char* key: {"setup_writedir", "setup_config", "m0_autotest", "m0_quitframe", "m0_scenario", "ai_log", "match_probe", "e2e_player",
				"e2e_plan", "rng_seed", "build_describe", "net_hash", "net_orders", "net_quitframe", "fe_netsecs", "fe_lobby", "fe_probe"})
			if (facts.Has(key)) t.Set(key, facts.Get(key));
		// A mode can explicitly set one of the catalog switches. Never append its
		// inherited value after it or the parser will silently undo the selection.
		for (const auto& line: facts.switches) {
			const auto begin = line.find_first_not_of(" \t");
			const auto end = line.find('=');
			if (begin < end && end != std::string::npos) {
				const auto key = line.substr(begin, end - begin);
				if (style.plain.contains(key) && cfg.options.contains(key)) continue;
			}
			t.Raw(line);
		}
		for (const char* key: {"fe_loadvariant", "fe_loadprobe"}) if (facts.Has(key)) t.Set(key, facts.Get(key));
		// the stress harness (Host/MockPlayers.h): its own options, and mp_x_<key> as the match's <key>. Last, so they win.
		for (const auto& [key, value]: facts.options) {
			static constexpr std::string_view OTHER = "mp_x_";
			if (key.starts_with(OTHER)) t.Set(key.substr(OTHER.size()), value);
			else if (key.starts_with("mp_")) t.Set(key, value);
		}
		if (!facts.Get("fe_next").empty()) t.Set("fe_test", facts.Get("fe_next"));
		t.Close();
	}
	// Core/MatchStart/Seats.h: "team:side:point" of each army that shares an earlier one's team (army_control=common)
	std::vector<std::string> Further() const {
		std::vector<std::string> out;
		std::set<int> owned;
		const auto mode = cfg.Option("spawn");   // the slots' spots hold in fixed mode alone, as MatchKeys
		const bool fixed = mode.empty() || mode == "fixed";
		for (size_t i = 0; i < list.size(); ++i) {
			if (owned.insert(plan.teamOf[i]).second) continue;
			int point = -1;
			for (const auto& pair: Split(fixed ? cfg.Option("start_positions") : std::string(), ',')) {
				const size_t colon = pair.find(':');
				if (colon != std::string::npos && std::atoi(pair.c_str()) == list[i].slot) point = std::atoi(pair.c_str() + colon + 1) - 1;
			}
			out.push_back(std::to_string(plan.teamOf[i]) + ":" + list[i].s->faction + ":" + std::to_string(point));
		}
		return out;
	}
	void Player(const std::string& name, const std::string& password, int team, int spectator) {
		t.Open("PLAYER" + std::to_string(players++));
		t.Set("Name", name);
		if (!password.empty()) t.Set("Password", password);
		t.Set("Team", team);
		t.Set("Spectator", spectator);
		t.Close();
	}
	// real humans (the lobby) have a password each, on their army's team; observers have no army
	void Players() {
		const int mine = plan.teamOf.empty() ? 0 : plan.teamOf[0];
		if (!cfg.watch) leaderOf[mine] = 0;   // a watching host leads only the computer armies (Teams)
		Player(me, "", mine, watching ? 1 : 0);
		for (size_t i = 0; i < list.size(); ++i) {
			const auto& s = *list[i].s;
			if (s.kind != "human" || s.password.empty()) continue;
			leaderOf.try_emplace(plan.teamOf[i], players);
			Player(s.name, s.password, plan.teamOf[i], 0);
		}
		for (const auto& s: cfg.slots) if (s.kind == "observer" && !s.password.empty()) Player(s.name, s.password, 0, 1);
	}
	void Ais() {
		int n = 0;
		for (size_t i = 0; i < list.size(); ++i) {
			const auto& s = *list[i].s;
			if (allyOf.try_emplace(Group(i), static_cast<int>(allyOf.size())).second) lobbyOf.push_back(list[i].Alliance());
			if ((s.kind == "me" && !style.observe) || (s.kind == "human" && !s.password.empty())) continue;
			t.Open("AI" + std::to_string(n++));
			t.Set("Name", s.name.empty() ? "Opponent" + std::to_string(i + (cfg.watch ? 1 : 0)) : s.name);
			t.Set("ShortName", style.ai);
			if (!style.aiVersion.empty()) t.Set("Version", style.aiVersion);
			t.Set("Team", plan.teamOf[i]);
			t.Set("Host", 0);
			t.Close();
		}
	}
	void Teams() {
		for (const int owner: plan.owners) {
			const auto& army = list[owner];
			const int team = plan.teamOf[owner];
			t.Open("TEAM" + std::to_string(team));
			t.Set("TeamLeader", leaderOf.contains(team) ? leaderOf[team] : 0);
			t.Set("AllyTeam", allyOf[Group(owner)]);
			t.Set("Side", army.s->faction);
			t.Set("RGBColor", ColourOf(army.s->colour, army.slot).rgb);
			t.Close();
		}
		for (size_t a = 0; a < allyOf.size(); ++a) {
			t.Open("ALLYTEAM" + std::to_string(a));
			int n = 0;   // unlocked teams: lobby teammates start allied, each in its own allyteam so they may break it (15-006)
			for (size_t b = 0; b < allyOf.size(); ++b)
				if (b != a && lobbyOf[b] == lobbyOf[a]) t.Set("Ally" + std::to_string(n++), static_cast<int>(b));
			t.Set("NumAllies", n);
			t.Close();
		}
	}

	const Config& cfg;
	const ScriptFacts& facts;
	const ScriptStyle& style;
	std::vector<Army> list;
	TeamPlan plan;
	std::string me;
	bool watching;               // the local player is an observer
	ScriptText t;
	int players = 0;
	std::map<int, int> leaderOf, allyOf;
	std::vector<int> lobbyOf;   // allyteam index -> lobby alliance
	// PARITY:15-006 with teams_locked off an army is its own allyteam (keyed past any lobby team number), so alliances can break in game
	int Group(size_t i) const { return cfg.Option("teams_locked") == "0" ? (1 << 20) + plan.teamOf[i] : list[i].Alliance(); }
};

inline std::string JoinScript(const std::string& host, const std::string& port, const std::string& name, const std::string& password) {
	ScriptText t;
	t.Open("GAME");
	t.Set("HostIP", host);
	t.Set("HostPort", port);
	t.Set("IsHost", 0);
	t.Set("MyPlayerName", name);
	t.Set("MyPasswd", password);
	t.Close();
	return t.Text();
}

// The spectator needs a living, inert team to own the exhibits.
inline std::string ShowcaseScript(const Catalog& catalog, const std::string& side, const ScriptFacts& facts) {
	Config cfg;
	cfg.map = catalog.MapName("Showcase Tundra 0.0.1");
	cfg.options = {{"kt1_showcase", Value("1")}, {"fog", Value("0")}, {"m1_victory", Value("sandbox")}};
	Slot display;
	display.kind = "me";
	display.faction = side;
	display.team = display.colour = 1;
	cfg.slots = {display};
	return MatchScript::Text(cfg, facts, {{"kt1_showcase"}, "NullAI", "0.1", true});
}

// the front end as a game: the player and a do-nothing opponent on a plain map
inline std::string MenuScript(const std::string& map, const std::string& side, const std::string& writeDir, const std::string& config, const ScriptFacts& f) {
	ScriptText t;
	t.Open("GAME");
	t.Set("GameType", f.game);
	t.Set("MapName", map);
	t.Set("IsHost", 1);
	t.Set("HostIP", "127.0.0.1");
	t.Set("HostPort", 0);
	t.Set("MyPlayerName", "Owner");
	t.Set("StartPosType", 0);
	t.Set("GameStartDelay", 0);
	t.Open("MODOPTIONS");
	t.Set("setup_menu", 1);
	t.Set("frontend", 1);
	t.Set("setup_writedir", writeDir);
	t.Set("setup_config", config);
	for (const char* key: {"build_describe", "ask_look", "ai_log", "match_probe", "e2e_player", "e2e_plan", "rng_seed", "ai_levels"})
		if (!f.Get(key).empty()) t.Set(key, f.Get(key));
	for (const auto& line: f.switches) t.Raw(line);
	t.Close();
	t.Open("PLAYER0");
	t.Set("Name", "Owner");
	t.Set("Team", 0);
	t.Set("Spectator", 0);
	t.Close();
	t.Open("AI0");
	t.Set("Name", "Opponent");
	t.Set("ShortName", "NullAI");
	t.Set("Version", "0.1");
	t.Set("Team", 1);
	t.Set("Host", 0);
	t.Close();
	for (int team = 0; team < 2; ++team) {
		t.Open("TEAM" + std::to_string(team));
		t.Set("TeamLeader", 0);
		t.Set("AllyTeam", team);
		t.Set("Side", side);
		t.Set("RGBColor", team == 0 ? "0.15 0.35 0.95" : "0.95 0.3 0.1");
		t.Close();
	}
	for (int team = 0; team < 2; ++team) {
		t.Open("ALLYTEAM" + std::to_string(team));
		t.Set("NumAllies", 0);
		t.Close();
	}
	t.Close();
	return t.Text();
}

} // namespace KT1::Core::Front

#endif
