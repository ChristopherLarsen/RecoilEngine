/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the seats of a common army (army_control=common). PARITY:lua.nx2 lua/simInit.lua:479-538: every human army spawns its own
// commander at its own start and the armies are merged after it lands, so the one army has each player's commander, stores and caps.
// Ours shares one engine team from the start, so the further players are laid out and given their commanders here. No engine include.

#ifndef KT1_CORE_MATCHSTART_SEATS_H
#define KT1_CORE_MATCHSTART_SEATS_H

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/MatchStart/StartLayout.h"

namespace KT1::Core::MatchStart {

struct Seat {                  // a further player of a shared army
	int32_t team = 0;
	std::string side;          // empty: the team's
	int32_t point = -1;        // the chosen map spot from 0, -1: none
};

// players: the players of each team that may share (not spectators, no computer). listed: the launcher's option common_players,
// "team:side:point,..." (absent in a hand-written script: the team's side, no chosen spot). One seat for each player past the first.
inline std::vector<Seat> FurtherSeats(const std::string& listed, const std::map<int32_t, int32_t>& players) {
	std::vector<Seat> rows;
	for (size_t from = 0; from < listed.size();) {
		const size_t to = std::min(listed.find(',', from), listed.size());
		const std::string row = listed.substr(from, to - from);
		const size_t a = row.find(':'), b = a == std::string::npos ? a : row.find(':', a + 1);
		if (b != std::string::npos)
			rows.push_back({std::atoi(row.c_str()), row.substr(a + 1, b - a - 1), std::atoi(row.c_str() + b + 1)});
		from = to + 1;
	}
	std::vector<Seat> out;
	for (const auto& [team, count] : players) {
		auto row = rows.begin();
		for (int32_t i = 1; i < count; ++i) {
			row = std::find_if(row, rows.end(), [team](const Seat& s) { return s.team == team; });
			if (row != rows.end()) out.push_back(*row++);
			else out.push_back({team, "", -1});
		}
	}
	return out;
}

constexpr float SEAT_GAP = 128;   // DESIGN: elmos beside the army's start, on a map that lists no further spot

// The further players take part in the start layout as armies of their own, after the teams: their chosen spot in fixed spawn, a
// drawn one in the others, as the original's armies do before the merge. seats: those of the teams; starts: the teams' own start
// positions, in the teams' order, used where the spec lists too few points.
inline void AddSeats(Spec& spec, const std::vector<int32_t>& teams, const std::vector<Seat>& seats, const std::vector<Point>& starts) {
	const size_t n = teams.size() + seats.size();
	const auto Of = [&teams](int32_t team) {
		return static_cast<size_t>(std::find(teams.begin(), teams.end(), team) - teams.begin());
	};
	const bool listed = spec.points.size() >= n;
	if (!listed) {
		spec.points = starts;
		std::map<int32_t, int32_t> nth;
		for (const Seat& s : seats) {
			const Point at = starts[Of(s.team)];
			spec.points.push_back({at.x + SEAT_GAP * static_cast<float>(++nth[s.team]), at.z});
		}
	}
	spec.armies.resize(n);
	if (spec.alliances.size() == teams.size()) {
		for (const Seat& s : seats) {
			const int32_t alliance = spec.alliances[Of(s.team)];
			spec.alliances.push_back(alliance);
		}
	}
	const bool chosen = listed && std::any_of(seats.begin(), seats.end(), [](const Seat& s) { return s.point >= 0; });
	if (spec.preferred.empty() && !chosen) return;
	spec.preferred.resize(n, 0);
	for (size_t j = 0; j < seats.size(); ++j)
		if (listed && seats[j].point >= 0) spec.preferred[teams.size() + j] = seats[j].point + 1;
}

} // namespace KT1::Core::MatchStart

#endif
