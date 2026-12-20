/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the statistics the post-game screen shows (stats_recorder.lua): unit classes and counts. No engine include.

#ifndef KT1_CORE_MATCHSTATS_STATE_H
#define KT1_CORE_MATCHSTATS_STATE_H

#include <algorithm>
#include <array>
#include <optional>
#include <utility>
#include <cmath>
#include <string_view>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace KT1::Core::MatchStats {

constexpr uint32_t SAVE_VERSION = 5;   // DESIGN: v2 classes, v3 fighting samples, v4 blueprint statistics, v5 integer values
constexpr int32_t KINDS = 3, CLASSES = 6;   // DESIGN (stats_recorder.lua)
enum Kind : int32_t { Built, Lost, Kills };
enum Class : int32_t { Commander, Super, Air, Naval, Structure, Land };
constexpr std::array<const char*, KINDS> KIND_NAMES = {"built", "lost", "kills"};
constexpr std::array<const char*, CLASSES> CLASS_NAMES = {"commander", "super", "air", "naval", "structure", "land"};
constexpr float SUPER_TIER = 4;   // DESIGN (2026-10-26): the owner may redraw the classes

struct DefFacts {
	bool commandUnit = false, canFly = false;
	float tier = 1, speed = 0, minWaterDepth = 0;
};
inline Class ClassOf(const DefFacts& d) {
	if (d.commandUnit) return Commander;
	if (d.tier >= SUPER_TIER) return Super;
	if (d.canFly) return Air;
	if (d.speed <= 0) return Structure;
	if (d.minWaterDepth > 0) return Naval;
	return Land;
}
// audit-score-stats: every class a unit belongs to, as the original's score counts by category (LAND, AIR, NAVAL, COMMAND,
// EXPERIMENTAL, STRUCTURE): a commander also counts as land, a super unit also by how it moves. Bit (1 << class).
inline uint32_t ClassesOf(const DefFacts& d) {
	const Class own = ClassOf(d);
	DefFacts plain = d;
	plain.commandUnit = false;
	plain.tier = 1;
	const Class moves = ClassOf(plain);
	return (1u << own) | ((own == Commander || own == Super) ? (1u << moves) : 0u);
}

// SCO-001, 15-073. Value and commander credit cannot be recovered from kill counts.
struct Fighting {
	float massDestroyed = 0, massLost = 0, energyDestroyed = 0, energyLost = 0, commanders = 0;
	template<class A> void Walk(A& a) { a(massDestroyed, massLost, energyDestroyed, energyLost, commanders); }
};

// 15-018/019: a path names one statistic, with an army total and optional per-definition values.
// Category tags can be authored as either native words or comma-separated roster classes.
inline bool HasTag(std::string_view tags, std::string_view wanted) {
	const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : int(c); };
	while (!tags.empty() && !wanted.empty()) {
		const auto end = tags.find_first_of(" ,\t\r\n");
		const auto token = tags.substr(0, end);
		if (std::equal(token.begin(), token.end(), wanted.begin(), wanted.end(),
			[&](char a, char b) { return lower(a) == lower(b); })) return true;
		if (end == std::string_view::npos) break;
		tags.remove_prefix(end + 1);
	}
	return false;
}

struct StatV4 {
	std::string name;
	float value = 0;
	std::map<int32_t, float> blueprints;

	template<class A> void Walk(A& a) { a(name, value, blueprints); }
};

struct Stat : StatV4 {
	std::optional<int32_t> integer;

	void SetInteger(int32_t n) {
		integer = n;
		value = static_cast<float>(n);
	}
	template<class Matches> float Sum(Matches matches) const {
		float total = 0;
		for (const auto& [id, n] : blueprints)
			if (matches(id)) total += n;
		return total;
	}
	float Get(int32_t def) const {
		if (def == 0) return value;
		const auto it = blueprints.find(def);
		return it == blueprints.end() ? 0.0f : it->second;
	}
	void Set(int32_t def, float n) {
		integer.reset();
		if (def == 0) value = n;
		else {
			auto& previous = blueprints[def];
			value += n - previous;
			previous = n;
		}
	}
	template<class A> void Walk(A& a) { StatV4::Walk(a); a(integer); }
};

// A query builds only its own subtree. Leaves refer to the stored rows in insertion order.
// Intermediate nodes can have independent values, so a parent never implicitly sums its children.
struct StatNode {
	std::string name;
	const Stat* row = nullptr;
	std::vector<StatNode> children;
	void Add(std::string_view suffix, const Stat& stat) {
		StatNode* node = this;
		while (!suffix.empty()) {
			const auto end = suffix.find('_');
			const auto token = suffix.substr(0, end);
			if (!token.empty()) {
				auto& siblings = node->children;
				auto it = std::find_if(siblings.begin(), siblings.end(), [&](const StatNode& p) { return p.name == token; });
				node = it == siblings.end() ? &siblings.emplace_back(StatNode{std::string(token)}) : &*it;
			}
			if (end == std::string_view::npos) break;
			suffix.remove_prefix(end + 1);
		}
		node->row = &stat;
	}
};
constexpr std::array<const char*, KINDS> STAT_NAMES = {"Units_History", "Units_Killed", "Enemies_Killed"};

struct State {
	std::map<int32_t, std::vector<Stat>> stats;
	const Stat* Find(int32_t team, const std::string& name) const {
		const auto it = stats.find(team);
		if (it != stats.end())
			for (const auto& row: it->second) if (row.name == name) return &row;
		return nullptr;
	}
	float Get(int32_t team, const std::string& name, int32_t def = 0) const {
		const auto* row = Find(team, name);
		return row ? row->Get(def) : 0.0f;
	}
	StatNode Tree(int32_t team, const std::string& path) const {
		StatNode root{path.substr(path.rfind('_') + 1)};
		const auto it = stats.find(team);
		if (it == stats.end()) return root;
		const std::string prefix = path.empty() ? "" : path + "_";
		for (const auto& row: it->second) {
			if (row.name == path) root.row = &row;
			else if (row.name.starts_with(prefix)) root.Add(std::string_view(row.name).substr(prefix.size()), row);
		}
		return root;
	}
	Stat& Named(int32_t team, const std::string& name) {
		auto& rows = stats[team];
		for (auto& row: rows) if (row.name == name) return row;
		return rows.emplace_back(Stat{StatV4{name}});
	}
	bool begun = false;
	int32_t commandDeaths = 0;
	std::map<int32_t, int32_t> counts;   // by team, kind and class
	static int32_t Key(int32_t team, Kind k, Class c) { return (team * KINDS + k) * CLASSES + c; }
	int32_t Bump(int32_t team, Kind k, Class c, int32_t def = 0) {
		auto& row = Named(team, STAT_NAMES[k]);
		row.Set(def, row.Get(def) + 1.0f);
		if (row.value >= -2147483648.0f && row.value < 2147483648.0f && std::trunc(row.value) == row.value)
			row.integer = static_cast<int32_t>(row.value);
		int32_t& n = counts[Key(team, k, c)];
		n = n + 1;
		return n;
	}
	// audit-score-stats: one unit counted once in its statistic row and once in each of its classes
	template<class F> void BumpAll(int32_t team, Kind k, uint32_t classes, int32_t def, F&& shown) {
		bool row = false;
		for (int32_t c = 0; c < CLASSES; ++c) {
			if (!(classes & (1u << c))) continue;
			if (!row) { shown(static_cast<Class>(c), Bump(team, k, static_cast<Class>(c), def)); row = true; }
			else shown(static_cast<Class>(c), ++counts[Key(team, k, static_cast<Class>(c))]);
		}
	}
	// 18-027: the counts over time, per team: one sample is the step, then KINDS * CLASSES counts (kind major)
	static constexpr int32_t SAMPLE = 1 + KINDS * CLASSES;
	std::map<int32_t, std::vector<int32_t>> series;
	void Sample(int32_t team, int32_t step) {
		auto& s = series[team];
		s.push_back(step);
		for (int32_t k = 0; k < KINDS; ++k)
			for (int32_t c = 0; c < CLASSES; ++c) {
				const auto it = counts.find(Key(team, static_cast<Kind>(k), static_cast<Class>(c)));
				s.push_back(it != counts.end() ? it->second : 0);
			}
	}
	std::map<int32_t, std::map<int32_t, Fighting>> fighting;   // team -> statistics frame -> running totals
	const Fighting* At(int32_t team, int32_t frame) const {
		const auto t = fighting.find(team);
		if (t == fighting.end()) return nullptr;
		const auto item = t->second.find(frame);
		return item == t->second.end() ? nullptr : &item->second;
	}
	template<class A> void Walk(A& a) { a(begun, commandDeaths, counts, series, fighting, stats); }
	template<class A> bool Read(A& a, uint32_t version) {
		if (version < 1 || version > SAVE_VERSION) return false;
		a(begun, commandDeaths, counts);
		if (version >= 2) a(series); else series.clear();
		if (version >= 3) a(fighting); else fighting.clear();
		if (version >= 5) a(stats);
		else if (version == 4) {
			std::map<int32_t, std::vector<StatV4>> saved;
			a(saved);
			stats.clear();
			for (auto& [team, rows] : saved)
				for (auto& row : rows) stats[team].push_back(Stat{std::move(row)});
		} else {
			stats.clear();
			// Older saves retain class totals but cannot identify the original blueprints.
			for (const auto& [key, n]: counts) {
				if (key < 0) continue;
				Named(key / CLASSES / KINDS, STAT_NAMES[key / CLASSES % KINDS]).value += static_cast<float>(n);
			}
		}
		return a.Ok();
	}
};

} // namespace KT1::Core::MatchStats

#endif
