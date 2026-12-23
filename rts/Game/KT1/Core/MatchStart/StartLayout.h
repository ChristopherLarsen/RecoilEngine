/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the start layout (game-build gamedata/mch_logic.lua, REQ MCH-005 R1 to R3, R6, R8), in float as the game's Lua has it. No engine include.

#ifndef KT1_CORE_MATCHSTART_LAYOUT_H
#define KT1_CORE_MATCHSTART_LAYOUT_H

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace KT1::Core::MatchStart {

// Initialize can publish markers before all start points are final.
// Refresh the coordinates at GameStart without reshuffling the armies.
class LayoutSeed {
public:
	template<class Draw> float For(const std::string& mode, std::optional<float> option, Draw draw) {
		if (option) return *option;
		if (mode == "fixed") return 1.0f;
		if (!chosen) chosen = draw();
		return *chosen;
	}
private:
	std::optional<float> chosen;
};

// R8: Park-Miller on a scrambled seed, in float
class Rng {
public:
	explicit Rng(float seed);
	int32_t Next(int32_t n);               // 1 to n
private:
	float Step();
	float s = 1;
};

struct Point { float x = 0, z = 0; };
struct Army {                              // a slot from 1, by place
	bool rated = false;
	float rating = 0;
};
struct Spec {
	std::string mode, autoTeam;
	std::vector<Point> points;             // one or more per army
	std::vector<Army> armies;              // slot i + 1
	std::vector<int32_t> preferred;        // by army: selected map point from 1, 0 for a free slot
	std::vector<int32_t> alliances;        // actual lobby alliances, where the lobby already formed teams
	float centreX = 0, centreZ = 0, seed = 1;
	float flexTolerance = 0;               // handed in by the data and the Lua door; balanced_flex is now the fixed 95 %
};
struct Layout {
	std::vector<int32_t> pointOf, team;    // by slot - 1: the point from 1 (0: none); the team (0: none)
};

// R6: top_bottom, left_right, odd_even; "none": empty. at: each slot's point
std::vector<int32_t> AutoTeams(const std::string& pattern, const std::vector<Point>& at, float centreX, float centreZ);
std::vector<std::vector<int32_t>> Subsets(int32_t n, int32_t k);   // of 1 to n, lexicographic
Layout Assign(const Spec& spec);

} // namespace KT1::Core::MatchStart

#endif
