/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the build key groups: which group an item belongs to, its place in the group's cycle, and the cycle (hud_buildkeys.lua,
// UI-GAP-013 v2). Engine-free.

#ifndef KT1_CORE_HUDBUILDKEYS_GROUPS_H
#define KT1_CORE_HUDBUILDKEYS_GROUPS_H

#include "Game/KT1/Core/Ident/UnitIdent.h"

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

// a word of a group: a role ("PGEN", "FAC-LAND") or the domain of mobile units ("NAV")
inline bool Names(const std::string& word, const Ident::Unit& is) {
	if (!is.Listed() || is.role == Ident::Role::Unknown || is.domain == Ident::Domain::Unknown) return false;
	return word == Ident::ROLES[static_cast<size_t>(is.role)] || word == Ident::DOMAIN_WORDS[static_cast<size_t>(is.domain)];
}

struct Group { std::string id, label; std::vector<std::string> structures, units; };
struct Wired { std::string group, path; int slot = UNLISTED; };   // a roster row (Q151)
struct Kind { std::string name, title; Ident::Unit is; bool structure = false; };   // a unit kind
struct Item { int id = 0, tier = 0, rank = 0; std::string title; };

struct Table {
	std::vector<Group> groups;
	std::map<std::string, Wired> wired;   // by the kind's name

	const Group* Find(const std::string& id) const {
		for (const auto& g: groups) if (g.id == id) return &g;
		return nullptr;
	}
	static std::optional<int> Rank(const std::vector<std::string>& wanted, const Ident::Unit& is) {   // from 1
		for (size_t i = 0; i < wanted.size(); ++i) if (Names(wanted[i], is)) return static_cast<int>(i) + 1;
		return std::nullopt;
	}
	// the item's place in a group's cycle; path "builder" or "factory"
	std::optional<Item> Place(const Group& g, bool builder, int id, const Kind& k) const {
		if (const auto w = wired.find(k.name); w != wired.end()) {
			if (w->second.group != g.id || w->second.path != (builder ? "builder" : "factory")) return std::nullopt;
			return Item{id, 0, w->second.slot, k.title};
		}
		if (k.structure != builder) return std::nullopt;
		const auto rank = Rank(builder ? g.structures : g.units, k.is);
		if (!rank) return std::nullopt;
		return Item{id, k.is.tier, *rank, k.title};
	}
	// the group whose key reaches a kind (build-cell labels, INT-63); empty: none
	std::string GroupOf(const Kind& k) const {
		if (const auto w = wired.find(k.name); w != wired.end()) return w->second.path == "start" ? std::string() : w->second.group;
		for (const auto& g: groups) if (Rank(k.structure ? g.structures : g.units, k.is)) return g.id;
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
