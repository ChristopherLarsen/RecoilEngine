/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the build key groups: which group an item belongs to, its place in the group's cycle, and the cycle (hud_buildkeys.lua,
// UI-GAP-013 v2). Engine-free.

#ifndef KT1_CORE_HUDBUILDKEYS_GROUPS_H
#define KT1_CORE_HUDBUILDKEYS_GROUPS_H

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace KT1::Core::HudBuildKeys {

constexpr float RESET_MS = 1100.0f;       // hotbuildreset in hud_options.toml
constexpr float ResetSeconds(float ms = RESET_MS) {
	return std::clamp(ms, 100.0f, 5000.0f) / 1000.0f;
}
constexpr int UNLISTED = 99;              // DESIGN: the slot of a roster row without one
constexpr int NO_TIER = 9;                // DESIGN: the tier of a code without one

struct Code { std::set<std::string> tokens; int tier = NO_TIER; };
inline Code CodeOf(const std::string& code) {       // "T<tier>-<CLASS>-..."
	Code out;
	std::string rest = code;
	if (code.size() > 3 && code[0] == 'T' && code[1] >= '0' && code[1] <= '9' && code[2] == '-') {   // DESIGN: the tier's three characters
		out.tier = code[1] - '0';
		rest = code.substr(3);            // DESIGN: after them
	}
	std::string part;
	for (const char c: rest + "-") {
		if (c != '-') { part += c; continue; }
		if (!part.empty()) out.tokens.insert(part);
		part.clear();
	}
	return out;
}

struct Group { std::string id, label; std::vector<std::string> structures, units; };
struct Wired { std::string group, path; int slot = UNLISTED; };   // a roster row (Q151)
struct Kind { std::string name, title, code; bool structure = false; };   // a unit kind
struct Item { int id = 0, tier = 0, rank = 0; std::string title; };

struct Table {
	std::vector<Group> groups;
	std::map<std::string, Wired> wired;   // by the kind's name

	const Group* Find(const std::string& id) const {
		for (const auto& g: groups) if (g.id == id) return &g;
		return nullptr;
	}
	static std::optional<int> Rank(const std::vector<std::string>& wanted, const Code& code) {   // from 1
		for (size_t i = 0; i < wanted.size(); ++i) if (code.tokens.contains(wanted[i])) return static_cast<int>(i) + 1;
		return std::nullopt;
	}
	// the item's place in a group's cycle; path "builder" or "factory"
	std::optional<Item> Place(const Group& g, bool builder, int id, const Kind& k) const {
		if (const auto w = wired.find(k.name); w != wired.end()) {
			if (w->second.group != g.id || w->second.path != (builder ? "builder" : "factory")) return std::nullopt;
			return Item{id, 0, w->second.slot, k.title};
		}
		if (k.structure != builder) return std::nullopt;
		const auto code = CodeOf(k.code);
		const auto rank = Rank(builder ? g.structures : g.units, code);
		if (!rank) return std::nullopt;
		return Item{id, code.tier, *rank, k.title};
	}
	// the group whose key reaches a kind (build-cell labels, INT-63); empty: none
	std::string GroupOf(const Kind& k) const {
		if (const auto w = wired.find(k.name); w != wired.end()) return w->second.path == "start" ? std::string() : w->second.group;
		const auto code = CodeOf(k.code);
		for (const auto& g: groups) if (Rank(k.structure ? g.structures : g.units, code)) return g.id;
		return {};
	}
	static void Sort(std::vector<Item>& items) {        // R1
		std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
			if (a.tier != b.tier) return a.tier < b.tier;
			if (a.rank != b.rank) return a.rank < b.rank;
			return a.title < b.title;
		});
	}
};

// A group with one product has nothing to step through: each press queues one at once, as the original's key does. With more, a press
// replaces the last one until the cycle settles
constexpr bool QueuesAtOnce(size_t products) { return products == 1; }

struct Cycle {
	std::string group;
	std::vector<int> selection, choices;
	int index = 0;
	float t = 0.0f;
	bool running = false;

	bool Expired(float now, float reset) const { return now - t > reset; }

	// A change to any producer or option starts a new cycle, even when counts stay constant.
	struct Pick { int index; bool continued; };
	Pick Press(const std::string& g, const std::vector<int>& selected, const std::vector<Item>& items,
	           bool back, float now, float reset = ResetSeconds()) {
		const bool same = running && group == g && selection == selected && !Expired(now, reset) &&
			std::equal(choices.begin(), choices.end(), items.begin(), items.end(), [](int id, const Item& item) { return id == item.id; });
		const int n = static_cast<int>(items.size());
		index = same ? (index + (back ? n - 1 : 1)) % n : 0;
		if (!same) {
			group = g;
			selection = selected;
			choices.clear();
			for (const auto& item: items) choices.push_back(item.id);
		}
		t = now;
		running = true;
		return {index, same};
	}
};

} // namespace KT1::Core::HudBuildKeys

#endif
