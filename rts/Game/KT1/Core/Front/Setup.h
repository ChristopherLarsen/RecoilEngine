/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: a match being set up (the state of code/LuaUI/frontend/screens/skirmish.lua): its slots, its options and
// the rules of changing them. No engine include.

#ifndef KT1_CORE_FRONT_SETUP_H
#define KT1_CORE_FRONT_SETUP_H

#include "Catalog.h"
#include "Options.h"
#include "../MatchStart/StartLayout.h"

#include <array>

namespace KT1::Core::Front {

constexpr int MOST_ARMIES = 8;

struct Slot {
	std::string kind = "open";             // me, ai, human, observer, open, closed
	std::string faction, difficulty = "normal", level, name, password;   // empty: none
	int team = 0, colour = 0, start = 0;   // 0: not given
	bool Army() const { return kind == "me" || kind == "ai" || kind == "human"; }
	std::string Occupant() const {
		if (kind == "me") return "Me";
		if (kind == "open") return "Open";
		if (kind == "closed") return "Closed";
		if (kind == "human") return "Remote";
		return difficulty == "cheating" ? "AI Cheating" : "AI Normal";
	}
	Value ToValue() const {
		Value out = Value::Table();
		const auto text = [&out](const char* key, const std::string& s) { if (!s.empty()) out.Set(key, s); };
		const auto number = [&out](const char* key, int n) { if (n != 0) out.Set(key, n); };
		text("kind", kind);
		text("faction", faction);
		text("difficulty", difficulty);
		text("level", level);
		text("name", name);
		text("password", password);
		number("team", team);
		number("colour", colour);
		number("start", start);
		return out;
	}
	static Slot FromValue(const Value& v) {
		Slot s;
		s.kind = v.At("kind").Str("open");
		s.faction = v.At("faction").Str();
		s.difficulty = v.At("difficulty").Str("normal");
		s.level = v.At("level").Str();
		s.name = v.At("name").Str();
		s.password = v.At("password").Str();
		s.team = v.At("team").Int(0);
		s.colour = v.At("colour").Int(0);
		s.start = v.At("start").Int(0);
		return s;
	}
};

struct Config {
	std::string replay;   // set: the host plays this replay file and the others watch it with them
	std::string map;
	std::optional<std::string> title;
	std::vector<Slot> slots;
	std::map<std::string, Value> options, mapOptions;
	int port = 0;                       // a lobby game's port; 0: none
	bool watch = false;                 // the local seat has no army: this player observes the match

	int Count() const { return static_cast<int>(slots.size()); }
	// may be played again at a press of the button: not a network game, whose players are gone, nor one only watched
	bool Again() const { return port == 0 && !watch; }
	int Own() const {                   // the local player's slot, from 0; -1: none
		const auto s = std::find_if(slots.begin(), slots.end(), [](const Slot& o) { return o.kind == "me"; });
		return s == slots.end() ? -1 : static_cast<int>(s - slots.begin());
	}
	int Armies() const { return static_cast<int>(std::count_if(slots.begin(), slots.end(), [](const Slot& s) { return s.Army(); })); }
	std::string Option(const std::string& key) const {
		const auto o = options.find(key);
		return o == options.end() ? std::string() : o->second.Text();
	}
	bool CustomRestrictions() const {
		return !Option("restrict_kinds").empty() || !Option("restrict_presets").empty() || !Option("restrict_codes").empty()
			|| !Option("restrict_categories").empty() || !Option("restrict_units").empty();
	}
	// A setup saved with this mark names a cap the player saw with 1,000 as the standard. Without it, a 2,000 is the old
	// default, stored with every other option, and not a choice.
	static constexpr const char* CAP_MARK = "cap1000";
	Value ToValue() const {
		Value out = Value::Table(), list = Value::Table();
		out.Set("map", map);
		if (title) out.Set("title", *title);
		for (int i = 0; i < Count(); ++i) list.Set(i + 1, slots[i].ToValue());
		out.Set("slots", std::move(list));
		out.Set("options", Fields(options));
		out.Set(CAP_MARK, true);
		out.Set("mapOptions", Fields(mapOptions));
		if (port != 0) out.Set("port", port);
		if (watch) out.Set("watch", true);
		return out;
	}
	static Config FromValue(const Value& v) {
		Config out;
		out.map = v.At("map").Str();
		if (v.At("title").kind == Value::Kind::String) out.title = v.At("title").s;
		for (int i = 1; i <= v.At("slots").Length(); ++i) out.slots.push_back(Slot::FromValue(v.At("slots").At(i)));
		out.options = ToFields(v.At("options"));
		out.mapOptions = ToFields(v.At("mapOptions"));
		out.port = v.At("port").Int(0);
		out.watch = v.At("watch").Truthy() && out.Own() < 0;   // a seat with an army wins
		return out;
	}

private:
	static Value Fields(const std::map<std::string, Value>& fields) {
		Value out = Value::Table();
		for (const auto& [key, value]: fields) out.Set(key, value);
		return out;
	}
	static std::map<std::string, Value> ToFields(const Value& v) {
		std::map<std::string, Value> out;
		for (const auto& [key, value]: v.entries) if (key.kind == Value::Kind::String) out[key.s] = value;
		return out;
	}
};

// DESIGN (2026-10-26): original handles
inline const char* AiName(int i) {
	static constexpr const char* NAMES[] = {"Anvil", "Beacon", "Cairn", "Drift", "Flint", "Gantry", "Harrow", "Ingot"};
	return NAMES[(i - 1) % MOST_ARMIES];
}
inline const char* NextAiName(const std::string& name) {   // an unknown name is as the first
	for (int i = 1; i <= MOST_ARMIES; ++i) if (name == AiName(i)) return AiName(i + 1);
	return AiName(2);
}

class Setup {
public:
	Setup(const Catalog& c, std::vector<OptionRow> o): catalog(c), options(std::move(o)) {}

	Config cfg;

	const Map* MapInfo() const { return catalog.Find(cfg.map); }
	int SlotCount(const std::string& map) const {
		const auto* m = catalog.Find(map);
		return std::min(MOST_ARMIES, (m == nullptr ? 1 : m->maxOpponents) + 1);
	}
	Config Fresh(const std::string& map) const {
		Config c;
		c.map = map;
		for (int i = 1; i <= SlotCount(map); ++i) c.slots.push_back(NewSlot(i, i == 1 ? "me" : i == 2 ? "ai" : "open"));
		Defaults(c);
		return c;
	}
	void Defaults(Config& c) const { for (const auto& o: options) c.options.try_emplace(o.key, o.def); }
	// the remembered setup, if its map is still known
	std::optional<Config> Restore(const Value& last) const {
		if (!last.IsTable() || last.At("map").kind != Value::Kind::String) return std::nullopt;
		const Config old = Config::FromValue(last);
		Config c;
		c.map = catalog.PreviousMapName(old.map);
		const auto* map = catalog.Find(c.map);
		if (map == nullptr || old.slots.empty()) return std::nullopt;
		c.title = old.title;
		for (const auto& option: map->options) {
			const auto entry = old.mapOptions.find(option.key);
			if (entry != old.mapOptions.end()) c.mapOptions.emplace(option.key, Value(option.Choice(entry->second.Text())));
		}
		bool me = false;
		for (int i = 1; i <= old.Count(); ++i) {
			Slot s = old.slots[i - 1];
			s.faction = catalog.SideName(s.faction);
			s.password.clear();
			if (s.team == 0) s.team = i;
			if (s.colour == 0) s.colour = i;
			if (s.start == 0) s.start = i;
			if (s.name.empty()) s.name = AiName(i);
			me = me || s.kind == "me";
			c.slots.push_back(std::move(s));
		}
		for (const auto& o: options) if (const auto v = old.options.find(o.key); v != old.options.end()) c.options[o.key] = v->second;
		if (!last.At(Config::CAP_MARK).Truthy() && c.Option("unit_cap") == "2000") c.options.erase("unit_cap");
		Defaults(c);
		c.watch = old.watch && !me;
		if (!me && !c.watch) c.slots[0].kind = "me";
		ResolveStarts(c, map);
		ResolveColours(c, me || c.watch ? nullptr : &c.slots[0]);
		return c;
	}
	void ResizeSlots() {
		const int n = SlotCount(cfg.map);
		bool relocated = false;
		while (cfg.Count() > n) {
			const bool me = cfg.slots.back().kind == "me";
			cfg.slots.pop_back();
			if (me) {
				relocated = true;
				cfg.slots[0].kind = "me";   // the player never loses their slot to a smaller map
			}
		}
		while (cfg.Count() < n) cfg.slots.push_back(NewSlot(cfg.Count() + 1, "open"));
		ResolveStarts(cfg, MapInfo());
		ResolveColours(cfg, relocated ? &cfg.slots[0] : nullptr);
	}
	// "Me" takes another slot on purpose and opens the old one; the player's own slot is not switched away
	void SetOccupant(int i, const std::string& label) {
		auto& s = cfg.slots[i];
		if (s.kind == "me" && label != "Me") return;
		const bool wasAI = s.kind == "ai";
		if (label == "Me") for (auto& o: cfg.slots) if (o.kind == "me" && &o != &s) o.kind = "open";
		if (label == "Me") cfg.watch = false;
		s.kind = label == "Me" ? "me" : label == "Remote" ? "human" : label == "Open" ? "open" : label == "Closed" ? "closed" : "ai";
		if (s.kind == "ai") {
			s.difficulty = label == "AI Cheating" ? "cheating" : "normal";
			if (!wasAI) s.level = cfg.Option("ai_level");
		}
		ResolveColours(cfg, &s);
		AutoTeams(cfg.Option("auto_teams"));
	}
	// PARITY: lobby.lua becomeObserver: the player's slot opens, and an observer takes the first open slot; false: none is open
	bool Watch(bool on) {
		if (on == cfg.watch) return true;
		if (on) {
			if (const int own = cfg.Own(); own >= 0) cfg.slots[own].kind = "open";
			cfg.watch = true;
			AutoTeams(cfg.Option("auto_teams"));
			return true;
		}
		for (int i = 0; i < cfg.Count(); ++i) {
			if (cfg.slots[i].kind != "open") continue;
			SetOccupant(i, "Me");
			return true;
		}
		return false;
	}
	// PARITY: lobby.lua AIFillButton: every open slot gets a computer army of the room's level with a random faction; closed slots stay
	void FillWithAi() {
		for (auto& s: cfg.slots) {
			if (s.kind != "open") continue;
			s.kind = "ai";
			s.difficulty = cfg.Option("ai_difficulty") == "cheating" ? "cheating" : "normal";
			s.level = cfg.Option("ai_level");
			s.faction = "Random";
			ResolveColours(cfg, &s);
		}
		AutoTeams(cfg.Option("auto_teams"));
	}
	void ClearAi() {
		for (auto& s: cfg.slots) if (s.kind == "ai") s.kind = "open";
	}
	void AutoTeams(const std::string& mode) {
		if (mode.empty() || mode == "off") return;
		if (mode == "top vs bottom" || mode == "left vs right" || mode == "odd vs even") return SideTeams(mode);
		const int n = cfg.Armies();
		int k = 0, lead = cfg.Own();   // while watching the first army stands in for the player's
		for (int i = 0; cfg.watch && lead < 0 && i < cfg.Count(); ++i) if (cfg.slots[i].Army()) lead = i;
		for (int i = 1; i <= cfg.Count(); ++i) {
			auto& s = cfg.slots[i - 1];
			if (i - 1 == lead) s.team = 1;
			else if (s.Army()) {
				++k;
				if (mode == "me against all") s.team = 2;
				else if (mode == "me and half") s.team = 2 * k <= n - 1 ? 1 : 2;
			}
			if (mode == "free for all") s.team = i;
		}
	}
	// some rows act on the slots
	void SetOption(const std::string& key, const Value& v) {
		cfg.options[key] = v;
		if (key == "auto_teams") AutoTeams(v.s);
		for (auto& s: cfg.slots) {
			if (s.kind != "ai") continue;
			if (key == "ai_difficulty") s.difficulty = v.s;
			if (key == "ai_level") s.level = v.s;
		}
	}
	void SelectMap(const std::string& name) {
		cfg.map = name;
		cfg.mapOptions.clear();
		ResizeSlots();
		for (int i = 0; i < cfg.Count(); ++i) cfg.slots[i].start = i + 1;
		AutoTeams(cfg.Option("auto_teams"));
	}
	// the army of `slot` (from 0) takes a start position; an army already there takes the one it leaves
	void Place(int slot, int position) {
		auto& s = cfg.slots[slot];
		const int left = s.start == 0 ? slot + 1 : s.start;
		for (int i = cfg.Count() - 1; i >= 0; --i) {
			auto& o = cfg.slots[i];
			if ((o.start == 0 ? i + 1 : o.start) != position) continue;
			if (i != slot) o.start = left;
			break;
		}
		s.start = position;
		const auto mode = cfg.Option("auto_teams");
		if (mode == "top vs bottom" || mode == "left vs right") SideTeams(mode);
	}
	const std::vector<OptionRow>& Options() const { return options; }

private:
	// A remembered map revision may have fewer starts. Preserve occupied positions first
	// and give unused slots distinct positions so adding an opponent cannot duplicate one.
	static void ResolveStarts(Config& c, const Map* map) {
		const int last = map ? std::max(c.Count(), static_cast<int>(map->starts.size())) : c.Count();
		std::set<int> used;
		for (const bool occupied: {true, false}) {
			for (auto& s : c.slots) {
				if (s.Army() != occupied) continue;
				if (s.start < 1 || s.start > last || !used.insert(s.start).second) s.start = 0;
			}
		}
		int next = 1;
		for (auto& s : c.slots) if (s.start == 0) {
			while (used.contains(next)) ++next;
			s.start = next++;
		}
	}

	// Open slots don't reserve colours. Preserve existing armies' picks when a slot joins or a saved setup has duplicates.
	static void ResolveColours(Config& c, Slot* joining = nullptr) {
		std::array<bool, MOST_ARMIES + 1> used{};
		const auto reserve = [&](Slot& s) {
			if (!s.Army()) return;
			if (s.colour < 1 || s.colour > MOST_ARMIES || used[s.colour]) s.colour = 0;
			else used[s.colour] = true;
		};
		for (auto& s: c.slots) if (&s != joining) reserve(s);
		if (joining) reserve(*joining);
		for (auto& s: c.slots) {
			if (!s.Army() || s.colour != 0) continue;
			for (int i = 1; i <= MOST_ARMIES; ++i) if (!used[i]) {
				used[i] = true;
				s.colour = i;
				break;
			}
		}
	}
	// PARITY:15-055 the original's positional auto teams: the armies by their start position's side of the map's middle
	// (top vs bottom, left vs right) or by their slot number (odd vs even), into teams 1 and 2 (DESIGN: the two teams)
	void SideTeams(const std::string& mode) {
		if (mode == "odd vs even") {
			for (int i = 1; i <= cfg.Count(); ++i) if (cfg.slots[i - 1].Army()) cfg.slots[i - 1].team = i % 2 == 1 ? 1 : 2;
			return;
		}
		const Map* m = MapInfo();
		if (m == nullptr || m->starts.empty()) return;   // no positions known: the teams stay as they are
		std::vector<int> armies;
		std::vector<MatchStart::Point> at;
		float cx = 0, cz = 0;
		for (const auto& p: m->starts) cx += p[0], cz += p[1];
		cx /= static_cast<float>(m->starts.size()), cz /= static_cast<float>(m->starts.size());
		if (m->size != 0) cx = cz = static_cast<float>(m->size) / 2;   // the map's middle; unknown size: the starts' mean
		for (int i = 0; i < cfg.Count(); ++i) {
			const auto& s = cfg.slots[i];
			const int start = s.start == 0 ? i + 1 : s.start;
			if (!s.Army() || start < 1 || start > static_cast<int>(m->starts.size())) continue;
			armies.push_back(i);
			at.push_back({m->starts[start - 1][0], m->starts[start - 1][1]});
		}
		const auto team = MatchStart::AutoTeams(mode == "top vs bottom" ? "top_bottom" : "left_right", at, cx, cz);
		for (size_t k = 0; k < team.size(); ++k) cfg.slots[armies[k]].team = team[k];
	}
	Slot NewSlot(int i, const char* kind) const {
		Slot s;
		s.kind = kind;
		const size_t side = i == 1 ? 1 : 2;
		s.faction = catalog.sides.empty() ? std::string() : catalog.sides[std::min(side, catalog.sides.size()) - 1];
		s.team = s.colour = s.start = i;
		s.name = AiName(i);
		return s;
	}

	const Catalog& catalog;
	std::vector<OptionRow> options;
};

} // namespace KT1::Core::Front

#endif
