/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: what a start needs (code/LuaUI/frontend/lib/launch.lua): the check, the army list, the engine teams and
// the keys the match reads. The scripts are in Script.h. No engine include.

#ifndef KT1_CORE_FRONT_LAUNCH_H
#define KT1_CORE_FRONT_LAUNCH_H

#include "Setup.h"

#include <functional>

namespace KT1::Core::Front {

struct Colour {
	const char* name;
	const char* rgb;
	const char* hex;
};
// DESIGN (2026-10-26): the eight-colour set after the published Okabe-Ito colour-blind-safe palette (order: you first);
// the eighth is white (2026-10-28)
inline constexpr Colour COLOURS[MOST_ARMIES] = {
	{"Blue", "0.00 0.45 0.70", "#0072b2"}, {"Vermilion", "0.84 0.37 0.00", "#d55e00"}, {"Green", "0.00 0.62 0.45", "#009e73"},
	{"Yellow", "0.94 0.89 0.26", "#f0e442"}, {"Sky", "0.34 0.71 0.91", "#56b4e9"}, {"Orange", "0.90 0.62 0.00", "#e69f00"},
	{"Purple", "0.80 0.47 0.65", "#cc79a7"}, {"White", "0.95 0.95 0.95", "#f2f2f2"}};
inline const Colour& ColourOf(int colour, int slot) {
	const int c = colour == 0 ? slot : colour;
	return COLOURS[c >= 1 && c <= MOST_ARMIES ? c - 1 : 0];
}

struct Army {
	int slot = 0;                // from 1
	const Slot* s = nullptr;
	int Alliance() const { return s->team == 0 ? slot : s->team; }
};
// the occupied slots in order, the player's first (team 0); none without the player's, unless the player watches
inline std::vector<Army> Occupied(const Config& cfg) {
	std::vector<Army> list;
	for (int i = 0; i < cfg.Count(); ++i) if (cfg.slots[i].kind == "me") list.assign(1, {i + 1, &cfg.slots[i]});
	if (list.empty() && !cfg.watch) return list;
	for (int i = 0; i < cfg.Count(); ++i)
		if (cfg.slots[i].kind == "ai" || cfg.slots[i].kind == "human") list.push_back({i + 1, &cfg.slots[i]});
	return list;
}

struct Verdict {
	bool ok = true;
	std::string key, arg;        // the string of the reason
};
// 15 (first-minute plan): a solo start is allowed only for a local skirmish in Sandbox with the player alone. The
// match rules never end a Sandbox match by themselves (victory_mode "open"), so a lone army neither wins nor loses.
// A room, a competitive or any non-Sandbox start still needs an opponent.
inline bool SoloSandbox(const Config& cfg, bool local) {
	return local && !cfg.watch && cfg.Option("m1_victory") == "sandbox" && Occupied(cfg).size() == 1;
}
inline Verdict Check(const Config& cfg, const Catalog& catalog, bool local = false) {
	const auto list = Occupied(cfg);
	if (cfg.watch && list.size() < 2) return {false, "launch.need_armies", ""};
	if (list.empty()) return {false, "launch.need_self", ""};
	const bool solo = SoloSandbox(cfg, local);
	if (list.size() < 2 && !solo) return {false, "launch.need_opponent", ""};
	std::set<int> teams;
	for (const auto& a: list) teams.insert(a.Alliance());
	if (teams.size() < 2 && !solo) return {false, "launch.need_teams", ""};
	const auto* m = catalog.Find(catalog.MapName(cfg.map));
	if (m == nullptr) return {false, "launch.unknown_map", ""};
	if (static_cast<int>(list.size()) > m->maxOpponents + 1) return {false, "launch.map_room", std::to_string(m->maxOpponents + 1)};
	return {};
}

// 15-051: a random draw cannot displace an occupied slot when Setup resizes
// for the new map. Observers don't require their own start positions.
inline bool RandomAtStart(const Config& cfg) {
	const auto mode = cfg.Option("random_map");
	return mode == "1" || mode == "2";
}
inline std::vector<const Map*> RandomMaps(const Config& cfg, const Catalog& catalog, const MapFilter& filter,
		const std::function<bool(const std::string&)>& installed) {
	int needed = 0;
	for (int i = 0; i < cfg.Count(); ++i) if (cfg.slots[i].Army()) needed = i + 1;
	const bool official = cfg.Option("random_map") == "2";
	auto rows = catalog.Rows(filter);
	std::erase_if(rows, [&](const Map* m) {
		return m->maxOpponents + 1 < needed || (official && !m->official) || (installed && !installed(m->name));
	});
	return rows;
}

struct TeamPlan {
	std::vector<int> teamOf;     // an army's engine team, from 0
	std::vector<int> owners;     // the armies that own a TEAM block
};
// MCH-004 R3 common: the humans of one alliance share the first such army's team; computer armies never do
inline TeamPlan PlanTeams(const std::vector<Army>& list, bool common) {
	TeamPlan plan;
	std::map<int, int> humanTeam;
	int n = 0;
	for (size_t t = 0; t < list.size(); ++t) {
		const auto& s = *list[t].s;
		const bool shares = common && (s.kind == "me" || (s.kind == "human" && !s.password.empty()));
		const auto shared = humanTeam.find(list[t].Alliance());
		if (shares && shared != humanTeam.end()) {
			plan.teamOf.push_back(shared->second);
			continue;
		}
		plan.teamOf.push_back(n);
		plan.owners.push_back(static_cast<int>(t));
		if (shares) humanTeam[list[t].Alliance()] = n;
		++n;
	}
	return plan;
}

inline std::vector<std::string> Split(const std::string& s, char sep) {
	std::vector<std::string> out;
	size_t at = 0;
	while (at < s.size()) {
		const size_t end = std::min(s.find(sep, at), s.size());
		if (end > at) out.push_back(s.substr(at, end - at));
		at = end + 1;
	}
	return out;
}
inline std::string Join(const std::vector<std::string>& list) {
	std::string out;
	for (const auto& s: list) out += (out.empty() ? "" : ",") + s;
	return out;
}

// PARITY:15-087 the original's "revealed" spawns draw as their plain mode and show every army's start to all
constexpr std::string_view REVEAL = "_reveal";
constexpr std::string_view MIRRORED = "balanced_reveal_mirrored";   // PARITY:15-087 the one revealed mode named mid-word
inline bool Revealed(const std::string& spawn) { return spawn == MIRRORED || (spawn.size() > REVEAL.size() && spawn.ends_with(REVEAL)); }
inline std::string SpawnMode(const std::string& spawn) {
	if (spawn == MIRRORED) return "balanced";   // the registry mode; opt_spawn carries the mirrored variant
	return Revealed(spawn) ? spawn.substr(0, spawn.size() - REVEAL.size()) : spawn;
}

// the setup screen's option names to the keys the match reads (OUT-0031)
inline void MatchKeys(Config& cfg) {
	auto& o = cfg.options;
	// Both launch-time pools are "on" in the match's boolean registry.
	if (cfg.Option("random_map") == "2") o["random_map"] = Value(1);
	if (const auto spawn = o.find("spawn"); spawn != o.end()) {
		const std::string chosen = spawn->second.Text();
		o["start_mode"] = Value(SpawnMode(chosen));
		if (Revealed(chosen)) o["start_revealed"] = Value(1);
	}
	// The disconnect registry predates transfer-to-killer. Preserve the
	// shared policy explicitly even when the registry cannot encode it.
	if (cfg.Option("disconnect_share") == "same") {
		const auto share = cfg.Option("share_on_defeat");
		o["disconnect_share"] = Value(share.empty() || share == "killer" ? "share" : share);
		o["disconnect_same"] = Value(1);
	}
	// The legacy registry has no Recall command. Keep it out of the
	// regular share and signal the departure separately to Relations.
	const auto command = cfg.Option("disconnect_command");
	if (command == "recall" || command == "delayed") {
		o["disconnect_command"] = Value("keep");
		o["disconnect_recall"] = Value(command == "delayed" ? 2 : 1);
	}
	// 15-041: the match registry stores presence separately from allegiance.
	if (cfg.Option("civilian_alliance") == "removed") {
		o.erase("civilian_alliance");
		o["civilians"] = Value(0);
		o["civilian_reveal"] = Value(0);
	}
	const auto positions = cfg.Option("start_positions");
	const auto mode = cfg.Option("spawn");   // the slots' spots hold in fixed mode alone: random and balanced deal their own
	const bool fixed = mode.empty() || mode == "fixed";
	const auto pattern = cfg.Option("auto_teams");
	const bool positional = pattern == "top vs bottom" || pattern == "left vs right" || pattern == "odd vs even";
	if (positional) o["auto_team"] = Value(pattern == "top vs bottom" ? "top_bottom" : pattern == "left vs right" ? "left_right" : "odd_even");
	if (!positions.empty() && (fixed || positional || mode == MIRRORED)) {
		const auto list = Occupied(cfg);
		const auto plan = PlanTeams(list, cfg.Option("army_control") == "common");
		std::vector<std::string> spots;
		for (const auto& pair: Split(positions, ',')) {
			const size_t colon = pair.find(':');
			if (colon == std::string::npos) continue;
			const int slot = std::atoi(pair.c_str());
			for (const int t : plan.owners)   // one starting spot per shared army, chosen by its owner
				if (list[t].slot == slot) spots.push_back(std::to_string(plan.teamOf[t]) + ":" + std::to_string(std::atoi(pair.c_str() + colon + 1) - 1));
		}
		if (!spots.empty()) o[fixed ? "start_spots" : "start_group_points"] = Value(Join(spots));
	}
	std::vector<std::string> categories;
	for (const auto& kind: Split(cfg.Option("restrict_kinds"), ',')) {
		if (kind == "air" || kind == "naval") categories.push_back(kind);
		else if (kind == "land vehicles") categories.push_back("land");
		else if (kind == "structures: defence") categories.push_back("defence");
		else if (kind == "structures: economy") categories.push_back("economy");
	}
	if (!categories.empty()) o["restrict_categories"] = Value(Join(categories));
	for (const char* key: {"restrict_presets", "restrict_codes"})   // 15-070: named presets and the per-unit picker
		if (const auto v = cfg.Option(key); !v.empty()) o[key] = Value(v);
}

// "Random" slots get a side now; pick(n): 0 to n - 1
inline Config Resolve(const Config& cfg, const Catalog& catalog, const std::function<int(int)>& pick) {
	Config out = cfg;
	out.map = catalog.MapName(cfg.map);
	for (auto& s: out.slots) {
		s.faction = catalog.SideName(s.faction);
		if ((s.faction == "Random" || s.faction.empty()) && !catalog.sides.empty()) s.faction = catalog.sides[pick(static_cast<int>(catalog.sides.size()))];
	}
	MatchKeys(out);
	return out;
}

// a game title without what a start script cannot hold
inline std::string PlainTitle(std::string title) {
	for (char& c: title)
		if (std::string_view(";=[]{}").find(c) != std::string_view::npos || std::iscntrl(static_cast<unsigned char>(c))) c = ' ';
	return title;
}

// what the setup screen's Start hands over: plain options, AI names, the map's own options, the start positions
inline Config ForStart(const Config& cfg, const Catalog& catalog) {
	Config out = cfg;
	out.title.reset();
	out.mapOptions.clear();
	out.options["random_starts"] = Value(SpawnMode(cfg.Option("spawn")) == "random" ? 1 : 0);
	out.options["game_title"] = Value(PlainTitle(cfg.title.value_or("")));
	if (cfg.Option("ai_names") == "numbered") for (auto& s: out.slots) if (s.kind == "ai") s.name.clear();
	if (const auto* m = catalog.Find(cfg.map)) {
		for (const auto& o: m->options) {
			const auto v = cfg.mapOptions.find(o.key);
			out.mapOptions[o.key] = Value(v == cfg.mapOptions.end() ? o.def : o.Choice(v->second.Text()));
		}
	}
	std::vector<std::string> starts;
	for (int i = 0; i < cfg.Count(); ++i) {
		const int start = cfg.slots[i].start;
		starts.push_back(std::to_string(i + 1) + ":" + std::to_string(start == 0 ? i + 1 : start));
	}
	out.options["start_positions"] = Value(Join(starts));
	return out;
}

constexpr int REJOIN_HOURS = 6;  // DESIGN: longer than any match; an older entry is a stale crash
// the game this front end last joined, if it may still be running
inline bool CanRejoin(const Value& join, float now) {
	if (!join.IsTable() || !join.At("hostIP").Truthy() || !join.At("password").Truthy()) return false;
	const float at = join.At("at").n;
	return !(at > 0 && now - at > REJOIN_HOURS * 3600.0f);
}

// LuaUI/lib/build_stamp.lua: what names this build
struct BuildStamp {
	std::string describe, pin;
	bool dev = true;             // no VERSION file: a development launch
	static std::string Trim(const std::string& s) {
		size_t a = 0, b = s.size();
		while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
		while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
		return s.substr(a, b - a);
	}
	static BuildStamp Read(const std::string& file, const std::string& option) {
		BuildStamp out;
		for (const auto& line: Split(file, '\n')) {
			const size_t colon = line.find(':');
			if (colon == std::string::npos) continue;
			const auto key = Lower(Trim(line.substr(0, colon))), value = Trim(line.substr(colon + 1));
			if (value.empty()) continue;
			if (key == "game") {
				out.describe = value;
				out.dev = false;
			} else if (key == "engine") out.pin = value;
		}
		if (out.dev) {
			out.describe = option;
			out.pin.clear();
		}
		return out;
	}
	// the infolog's line, read by the game's tools/release/build_stamp.py: the engine's string has a space, so it comes last
	std::string Machine(const std::string& engine) const {
		std::string game;
		for (const char c: describe) if (std::isspace(static_cast<unsigned char>(c)) == 0) game += c;
		return "[BUILD] game=" + (game.empty() ? "unknown" : game) + " engine=" + engine;
	}
	// the pin is the plain version: the build flags " (Headless)" and the sim rate " gs10" name no other engine
	static std::string PlainVersion(const std::string& engine) {
		std::string out = Trim(engine);
		if (const size_t flags = out.rfind(" ("); flags != std::string::npos && out.back() == ')') out.resize(flags);
		const size_t rate = out.rfind(" gs");
		if (rate != std::string::npos && rate + 3 < out.size() && out.find_first_not_of("0123456789", rate + 3) == std::string::npos) out.resize(rate);
		return out;
	}
	bool Fits(const std::string& engine) const { return pin.empty() || PlainVersion(pin) == PlainVersion(engine); }
	std::string Short() const { return describe.empty() ? "dev build" : describe + (dev ? " (dev)" : ""); }
};

} // namespace KT1::Core::Front

#endif
