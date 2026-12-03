/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the statistics the post-game screen shows (stats_recorder.lua): unit classes and counts. No engine include.

#ifndef KT1_CORE_MATCHSTATS_STATE_H
#define KT1_CORE_MATCHSTATS_STATE_H

#include <array>
#include <cstdint>
#include <map>

namespace KT1::Core::MatchStats {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: the save's format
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

struct State {
	bool begun = false;
	int32_t commandDeaths = 0;
	std::map<int32_t, int32_t> counts;   // by team, kind and class
	static int32_t Key(int32_t team, Kind k, Class c) { return (team * KINDS + k) * CLASSES + c; }
	int32_t Bump(int32_t team, Kind k, Class c) {
		int32_t& n = counts[Key(team, k, c)];
		n = n + 1;
		return n;
	}
	template<class A> void Walk(A& a) { a(begun, commandDeaths, counts); }
};

} // namespace KT1::Core::MatchStats

#endif
