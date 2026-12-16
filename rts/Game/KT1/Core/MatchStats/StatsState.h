/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the statistics the post-game screen shows (stats_recorder.lua): unit classes and counts. No engine include.

#ifndef KT1_CORE_MATCHSTATS_STATE_H
#define KT1_CORE_MATCHSTATS_STATE_H

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace KT1::Core::MatchStats {

constexpr uint32_t SAVE_VERSION = 4;   // DESIGN: v2 classes, v3 fighting samples, v4 named and blueprint statistics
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

// SCO-001, 15-073. Value and commander credit cannot be recovered from kill counts.
struct Fighting {
	float massDestroyed = 0, massLost = 0, energyDestroyed = 0, energyLost = 0, commanders = 0;
	template<class A> void Walk(A& a) { a(massDestroyed, massLost, energyDestroyed, energyLost, commanders); }
};

// 15-018/019: a path names one statistic, with an army total and optional per-definition values.
struct Stat {
	std::string name;
	float value = 0;
	std::map<int32_t, float> blueprints;

	float Get(int32_t def) const {
		if (def == 0) return value;
		const auto it = blueprints.find(def);
		return it == blueprints.end() ? 0.0f : it->second;
	}
	void Set(int32_t def, float n) {
		if (def == 0) value = n;
		else {
			auto& previous = blueprints[def];
			value += n - previous;
			previous = n;
		}
	}
	template<class A> void Walk(A& a) { a(name, value, blueprints); }
};
constexpr std::array<const char*, KINDS> STAT_NAMES = {"Units_History", "Units_Killed", "Enemies_Killed"};

struct State {
	std::map<int32_t, std::vector<Stat>> stats;
	float Get(int32_t team, const std::string& name, int32_t def = 0) const {
		const auto it = stats.find(team);
		if (it != stats.end())
			for (const auto& row: it->second) if (row.name == name) return row.Get(def);
		return 0.0f;
	}
	Stat& Named(int32_t team, const std::string& name) {
		auto& rows = stats[team];
		for (auto& row: rows) if (row.name == name) return row;
		return rows.emplace_back(Stat{name});
	}
	bool begun = false;
	int32_t commandDeaths = 0;
	std::map<int32_t, int32_t> counts;   // by team, kind and class
	static int32_t Key(int32_t team, Kind k, Class c) { return (team * KINDS + k) * CLASSES + c; }
	int32_t Bump(int32_t team, Kind k, Class c, int32_t def = 0) {
		auto& row = Named(team, STAT_NAMES[k]);
		row.Set(def, row.Get(def) + 1.0f);
		int32_t& n = counts[Key(team, k, c)];
		n = n + 1;
		return n;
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
		if (version >= 4) a(stats);
		else {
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
