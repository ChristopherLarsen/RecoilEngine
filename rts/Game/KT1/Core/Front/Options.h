/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the rows of the setup screen's options tabs (UI-SPEC SCR-02 "Options"). No engine include.

#ifndef KT1_CORE_FRONT_OPTIONS_H
#define KT1_CORE_FRONT_OPTIONS_H

#include "LuaText.h"

#include <initializer_list>
#include <map>

namespace KT1::Core::Front {

// a computer army's level or style; the first is the default
inline constexpr std::initializer_list<const char*> AI_LEVEL_NAMES = {"standard", "low", "hard", "mixed", "early_attack", "defensive", "tech", "random", "adaptive"};

// texts are string keys (literal: the text itself, development rows only)
struct OptionChoice {
	Value value;
	std::string text, help;             // text empty: the value as it is
};
struct OptionRow {
	std::string group, key, label, help;
	Value def;
	std::vector<OptionChoice> choices;  // none: the restriction picker's button
	bool literal = false;
};

// 18-176: launch scripts carry options either directly or under opt_, including false and zero.
inline std::string MatchValue(const OptionRow& row, const std::map<std::string, std::string>& options) {
	if (row.key == "disconnect_share") {
		const auto it = options.find(options.contains("disconnect_same") ? "disconnect_same" : "opt_disconnect_same");
		if (it != options.end() && (it->second == "1" || it->second == "true")) return "same";
	}
	if (row.key == "disconnect_command") {
		const auto it = options.find(options.contains("disconnect_recall") ? "disconnect_recall" : "opt_disconnect_recall");
		if (it != options.end() && it->second == "2") return "delayed";
		if (it != options.end() && (it->second == "1" || it->second == "true")) return "recall";
	}
	if (row.key == "civilian_alliance") {
		const auto it = options.find(options.contains("civilians") ? "civilians" : "opt_civilians");
		if (it != options.end() && (it->second == "0" || it->second == "false")) return "removed";
	}
	if (const auto i = options.find(row.key); i != options.end()) return i->second;
	if (const auto i = options.find("opt_" + row.key); i != options.end()) return i->second;
	return row.def.Text();
}

class OptionRows {
public:
	using Pair = std::pair<const char*, const char*>;
	std::vector<OptionRow> rows;

	OptionRow& Row(const char* group, const char* key, Value def, const char* text = nullptr) {
		base = std::string("skirmish.opt.") + (text == nullptr ? key : text);
		rows.push_back({group, key, base + ".label", base + ".help", std::move(def), {}, false});
		return rows.back();
	}
	// an id, its string's last word; help: one line per value
	void Named(const char* group, const char* key, const char* def, bool help, std::initializer_list<Pair> ids, const char* text = nullptr) {
		auto& r = Row(group, key, def, text);
		for (const auto& [id, word]: ids) r.choices.push_back({Value(id), base + ".v." + word, help ? base + ".vh." + word : std::string()});
	}
	void Named(const char* group, const char* key, bool help, std::initializer_list<const char*> ids, const char* text = nullptr) {
		auto& r = Row(group, key, *ids.begin(), text);          // the first is the default
		for (const char* id: ids) r.choices.push_back({Value(id), base + ".v." + id, help ? base + ".vh." + id : std::string()});
	}
	void Switch(const char* group, const char* key, int def, bool help, std::initializer_list<int> order) {
		auto& r = Row(group, key, def);
		for (const int v: order)
			r.choices.push_back({Value(v), v == 1 ? "skirmish.on" : "skirmish.off", help ? base + ".vh." + std::to_string(v) : std::string()});
	}
	void Numbers(const char* group, const char* key, int def, std::initializer_list<int> values) {
		auto& r = Row(group, key, def);
		for (const int v: values) r.choices.push_back({Value(v), "", ""});
	}

private:
	std::string base;
};

// the values and defaults are DESIGN
inline std::vector<OptionRow> SkirmishOptions(bool development) {
	OptionRows o;
	o.Switch("Team", "teams_locked", 1, true, {1, 0});
	o.Named("Team", "army_control", true, {"separate", "common", "focus", "union_on_disconnect", "union"});
	o.Named("Team", "auto_teams", "off", true, {{"off", "off"}, {"free for all", "ffa"}, {"me and half", "half"}, {"me against all", "vsall"},
		{"top vs bottom", "top_bottom"}, {"left vs right", "left_right"}, {"odd vs even", "odd_even"}});   // PARITY:15-055 the original's positional patterns
	o.Named("Game", "m1_victory", true, {"command", "team_command", "core", "annihilation", "sandbox"});
	o.Switch("Game", "score", 0, false, {0, 1});   // PARITY: the original lobby hides the score during the match by default
	o.Switch("Game", "start_base", 0, true, {0, 1});
	o.Switch("Game", "arrival_full", 1, true, {1, 0});   // owner 2027-01-01: the dropship's long arrival; 0: the short one
	o.Numbers("Game", "unit_cap", 1000, {125, 250, 375, 500, 625, 750, 875, 1000, 1250, 1500, 2000});
	o.Named("Team", "gift_units", true, {"all", "no_builders", "none"});
	o.Named("Team", "share_on_defeat", true, {"share", "keep", "neutral", "until_death", "partial", "killer", "defect", "civilian"});
	o.Named("Team", "unit_cap_share", "allies", true, {{"none", "none"}, {"allies", "allies"}, {"all", "all"}});   // PARITY:15-057 ShareUnitCap defaults to allies
	o.Named("Game", "start_resources", true, {"none", "small", "medium", "large"});
	auto& fog = o.Row("Game", "fog", 1);
	fog.choices = {{Value(1), "skirmish.opt.fog.v.1", "skirmish.opt.fog.vh.1"}, {Value(0), "skirmish.opt.fog.v.0", "skirmish.opt.fog.vh.0"}};
	o.Row("Game", "restrictions", "none");
	o.Switch("Game", "surplus", 1, false, {0, 1});
	o.Named("Game", "pause", "a few", false, {{"none", "none"}, {"a few", "few"}, {"unlimited", "unlimited"}});
	o.Numbers("Game", "truce", 0, {0, 60, 120, 300});
	for (auto& c: o.rows.back().choices) c.text = std::string("skirmish.opt.truce.v.") + (c.value.n == 0 ? "none" : "seconds");
	o.Numbers("Game", "protect_time", 0, {0, 1, 2, 3, 4, 5, 10, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60});   // PARITY: the no-rush times the original offers (NoRushOption), minutes
	for (auto& c: o.rows.back().choices) c.text = std::string("skirmish.opt.protect_time.v.") + (c.value.n == 0 ? "none" : "minutes");
	o.Named("Team", "disconnect_share", true, {"same", "keep", "share", "neutral", "until_death", "partial", "defect", "civilian"});
	o.Named("Team", "disconnect_command", true, {"destroy", "keep", "recall", "delayed", "share"});
	o.Numbers("Team", "disconnect_delay", 90, {10, 30, 90});   // PARITY:DisconnectionDelay seconds; regular (90) by default (15-081)
	for (auto& c: o.rows.back().choices) c.text = "skirmish.opt.disconnect_delay.v." + std::to_string(static_cast<int>(c.value.n));
	o.Named("Game", "game_speed", false, {"normal", "adjustable", "fast"}, "speed");
	o.Switch("Game", "speed_host_only", 0, false, {0, 1});
	o.Named("Game", "spawn", true, {"fixed", "random", "balanced", "balanced_flex",
		"random_reveal", "balanced_reveal", "balanced_reveal_mirrored", "balanced_flex_reveal"});   // PARITY:15-087 the original's revealed variants
	o.Row("Game", "random_map", 0).choices = {
		{Value(0), "skirmish.off", ""}, {Value(2), "skirmish.opt.random_map.v.2", ""}, {Value(1), "skirmish.opt.random_map.v.1", ""}};
	o.Switch("Game", "defeat_observe", 1, false, {0, 1});   // 15-099: defeated players become observers (on by default)
	o.Switch("Game", "cheats", 0, false, {0, 1});   // PARITY: a lobby row, off by default (15-040)
	o.Named("Team", "civilian_alliance", true, {"hostile", "neutral"});   // PARITY:15-041 the original's civilian alliance row, hostile by default
	o.rows.back().choices.push_back({Value("removed"), "skirmish.off", ""});
	o.Switch("Game", "civilian_reveal", 1, true, {1, 0});   // 15-041: reveal civilian structures by default
	o.Named("AI", "ai_difficulty", true, {"normal", "cheating"});
	o.Named("AI", "ai_level", false, AI_LEVEL_NAMES);
	o.Named("AI", "ai_names", true, {"handles", "numbered"});
	o.Switch("AI", "ai_replacement", 0, true, {0, 1});
	{   // 15-038: the cheating AI's multipliers, 0.5 to 5.9 by tenths, 1.5 by default (PARITY:CheatMult, PARITY:BuildMult)
		for (const char* key: {"ai_cheat_mult", "ai_build_mult"}) {
			auto& r = o.Row("AI", key, "1.5");
			for (int tenth = 5; tenth <= 59; ++tenth) r.choices.push_back({Value(std::to_string(tenth / 10) + "." + std::to_string(tenth % 10)), "", ""});
		}
		auto& tml = o.Row("AI", "ai_tml_random", "0");   // PARITY:TMLRandom percent, 0 and 2.5 to 20 by 2.5
		for (int half = 0; half <= 40; half += 5) tml.choices.push_back({Value(half % 2 == 0 ? std::to_string(half / 2) : std::to_string(half / 2) + ".5"), "", ""});
		for (const auto& [key, def]: {std::pair{"ai_land_expansions", "5"}, std::pair{"ai_naval_expansions", "4"}}) {   // PARITY:LandExpansionsAllowed, NavalExpansionsAllowed
			auto& r = o.Row("AI", key, def);
			for (int n = 0; n <= 8; ++n) r.choices.push_back({Value(std::to_string(n)), "", ""});
			r.choices.push_back({Value("unlimited"), "skirmish.opt.ai_expansions.v.unlimited", ""});
		}
		o.Switch("AI", "ai_omni", 1, true, {1, 0});   // PARITY:OmniCheat on by default
	}
	if (development) {
		o.rows.push_back({"Game", "dev_mode", "God Mode",
			"For testing: every build of your army takes 2 s, at its normal cost. All other rules hold, and AI armies are unchanged.",
			Value(0), {{Value(0), "skirmish.off", "The normal game."}, {Value(1), "skirmish.on", "Every build takes 2 s (your armies only)."}}, true});
	}
	return o.rows;
}

} // namespace KT1::Core::Front

#endif
