/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the maps and races a match can be set up with (code/gamedata/skirmish_setup.lua). No engine include.

#ifndef KT1_CORE_FRONT_CATALOG_H
#define KT1_CORE_FRONT_CATALOG_H

#include <algorithm>
#include <array>
#include <cctype>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace KT1::Core::Front {

struct MapOption {
	std::string key, label, desc, def;
	std::vector<std::pair<std::string, std::string>> values;   // key, label
	std::string Choice(const std::string& saved) const {
		for (const auto& entry: values) if (entry.first == saved) return saved;
		return values.empty() ? saved : def;
	}
};
struct Map {
	std::string name, title, label, description, version, biome, preview, sizeLabel, aiNotes;
	bool aiReady = true;
	int maxOpponents = 1, size = 0, sizeKm = 0;                // 0: not given
	std::vector<std::array<float, 2>> starts, resources;
	std::vector<MapOption> options;
	bool official = false;                                     // listed in the game's own map list, not found as an archive
};
struct Race {
	std::string key, display, side;
	std::vector<std::string> aliases;
};

// where a trailing "n.n.n" starts; npos: none
inline size_t VersionAt(const std::string& name) {
	size_t i = name.size();
	for (int part = 0; part < 3; ++part) {
		const size_t end = i;
		while (i > 0 && std::isdigit(static_cast<unsigned char>(name[i - 1]))) --i;
		if (i == end) return std::string::npos;
		if (part == 2) break;
		if (i == 0 || name[i - 1] != '.') return std::string::npos;
		--i;
	}
	return i;
}
// "Iron Badlands 0.0.4" -> "Iron Badlands"
inline std::string ShortName(const std::string& name) {
	const size_t digits = VersionAt(name);
	if (digits == std::string::npos) return name;
	size_t i = digits;
	while (i > 0 && std::isspace(static_cast<unsigned char>(name[i - 1]))) --i;
	return i == digits ? name : name.substr(0, i);
}
inline std::string VersionOf(const std::string& name) {
	const size_t i = VersionAt(name);
	return i == std::string::npos ? std::string() : name.substr(i);
}
inline std::string Lower(std::string s) {
	for (char& c: s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return s;
}
// the race a side's name stands for; null: none
inline const Race* RaceOf(const std::vector<Race>& races, const std::string& side) {
	const auto s = Lower(side);
	for (const auto& r: races)
		if (!s.empty() && (s == Lower(r.side) || s == Lower(r.display) || s == r.key || std::find(r.aliases.begin(), r.aliases.end(), s) != r.aliases.end())) return &r;
	return nullptr;
}

// the map's own label, else a size id (Small, Medium, Large, unknown)
inline std::string SizeClass(const Map* m) {
	if (m != nullptr && !m->sizeLabel.empty()) return m->sizeLabel;
	if (m == nullptr || m->size == 0) return "unknown";
	return m->size <= 3072 ? "Small" : m->size <= 5120 ? "Medium" : "Large";   // DESIGN (2026-10-25): maps without metadata
}

struct MapFilter {
	std::string players = "Any", size = "Any", ai = "Any", kind = "Any", text;   // kind: Any, Official, Custom
	bool Pass(const Map& m) const {
		const int n = m.maxOpponents + 1;
		if (players == "2" && n != 2) return false;
		if (players == "3-4" && (n < 3 || n > 4)) return false;
		if (players == "5+" && n < 5) return false;
		if (size != "Any" && SizeClass(&m) != size) return false;
		if (ai == "AI-ready" && !m.aiReady) return false;
		if ((kind == "Official" && !m.official) || (kind == "Custom" && m.official)) return false;
		return text.empty() || Lower(ShortName(m.name) + " " + m.biome).find(Lower(text)) != std::string::npos;
	}
};

class Catalog {
public:
	std::vector<Map> maps;
	std::vector<std::string> sides;                         // the engine sides in lobby order
	std::vector<Race> races;
	std::map<std::string, std::string> aliases, previous;   // a map's earlier names -> its name now
	std::set<std::string> owned;                            // every name of a map the game ships

	// one entry of data/owned_map_revisions.json
	void AddRevision(const std::string& legacy, const std::string& name, const std::vector<std::string>& earlier) {
		aliases[legacy] = name;
		owned.insert({legacy, name});
		for (const auto& p: earlier) {
			previous[p] = name;
			owned.insert(p);
		}
	}
	std::string MapName(const std::string& name) const {
		if (const auto p = previous.find(name); p != previous.end()) return p->second;
		const auto a = aliases.find(name);
		return a == aliases.end() ? name : a->second;
	}
	std::string PreviousMapName(const std::string& name) const {
		const auto p = previous.find(name);
		return p == previous.end() ? name : p->second;
	}
	const Map* Find(const std::string& name) const {
		for (const auto& m: maps) if (m.name == name) return &m;
		return nullptr;
	}
	// the side a stored race name means now; a name no race has comes back unchanged
	std::string SideName(const std::string& name) const {
		const auto want = Squash(name);
		const Race* found = nullptr;                          // a later race wins a shared name
		for (const auto& r: races) {
			bool same = Squash(r.key) == want || Squash(r.display) == want || Squash(r.side) == want;
			for (const auto& a: r.aliases) same = same || Squash(a) == want;
			if (same) found = &r;
		}
		return found == nullptr ? name : found->side;
	}
	std::vector<const Map*> Rows(const MapFilter& filter) const {
		std::vector<const Map*> out;
		for (const auto& m: maps) if (filter.Pass(m)) out.push_back(&m);
		std::sort(out.begin(), out.end(), [](const Map* a, const Map* b) {
			return a->maxOpponents != b->maxOpponents ? a->maxOpponents < b->maxOpponents : a->name < b->name;
		});
		return out;
	}

private:
	static std::string Squash(const std::string& s) {
		std::string out;
		for (const char c: s) if (std::isalnum(static_cast<unsigned char>(c))) out += c;
		return Lower(out);
	}
};

} // namespace KT1::Core::Front

#endif
