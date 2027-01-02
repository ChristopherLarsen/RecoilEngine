/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Whether the players' machines hold the same map data for the routes. Each machine keeps that data in a file and sends its checksum
// once it has loaded; with different data the same order takes another way, so the match would split. No engine include.

#ifndef KT1_MATCH_PATH_SUMS_H
#define KT1_MATCH_PATH_SUMS_H

#include <cstdint>
#include <vector>

namespace KT1::Core::MatchGuard {

constexpr std::uint32_t NO_SUM = 0;   // DESIGN: not sent yet, or a machine that could not write its file (the engine sends 0)

struct PathSum {
	int player = -1;
	std::uint32_t sum = NO_SUM;
};

// What most machines hold; on a tie what the first of them holds. NO_SUM: nobody has sent one.
inline std::uint32_t CommonSum(const std::vector<PathSum>& sums) {
	std::uint32_t best = NO_SUM;
	int most = 0;
	for (const PathSum& a : sums) {
		if (a.sum == NO_SUM) continue;
		int n = 0;
		for (const PathSum& b : sums) n += b.sum == a.sum ? 1 : 0;
		if (n <= most) continue;
		most = n;
		best = a.sum;
	}
	return best;
}

// Two players whose data differ, the one on its own first; odd -1: no two known sums differ.
struct PathSplit {
	int odd = -1, other = -1;
	explicit operator bool() const { return odd >= 0; }
	bool operator==(const PathSplit&) const = default;
};
inline PathSplit SplitOf(const std::vector<PathSum>& sums) {
	const std::uint32_t common = CommonSum(sums);
	PathSplit out;
	for (const PathSum& p : sums) {
		if (p.sum == NO_SUM) continue;
		int& place = p.sum == common ? out.other : out.odd;
		if (place < 0) place = p.player;
	}
	return out.odd >= 0 ? out : PathSplit{};
}

// Whether a player who comes back into a running match holds the data the match runs on.
inline bool MayReturn(const std::vector<PathSum>& sums, std::uint32_t own) {
	const std::uint32_t common = CommonSum(sums);
	return own == NO_SUM || common == NO_SUM || own == common;
}

} // namespace KT1::Core::MatchGuard

#endif
