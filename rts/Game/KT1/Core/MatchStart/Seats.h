/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the seats of a common army (army_control=common). PARITY:lua.nx2 lua/simInit.lua:479-538: every human army spawns its own
// commander at its own start and the armies are merged after it lands, so the one army has each player's commander, stores and caps.
// Ours shares one engine team from the start, so the further players' commanders and stores are given to it here. No engine include.

#ifndef KT1_CORE_MATCHSTART_SEATS_H
#define KT1_CORE_MATCHSTART_SEATS_H

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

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

// DESIGN: a further player's start: their chosen map spot if free, else the free spot nearest their army's, else beside it
struct Spot { float x = 0, z = 0; };
constexpr float SEAT_GAP = 128;   // DESIGN: elmos; nearer than this a spot is taken, and the step beside an army's start
inline Spot SeatSpot(const std::vector<Spot>& listed, const std::vector<Spot>& taken, int32_t chosen, Spot army, int32_t nth) {
	const auto free = [&taken](const Spot& p) {
		return std::none_of(taken.begin(), taken.end(), [&p](const Spot& t) {
			return (p.x - t.x) * (p.x - t.x) + (p.z - t.z) * (p.z - t.z) < SEAT_GAP * SEAT_GAP;
		});
	};
	if (chosen >= 0 && static_cast<size_t>(chosen) < listed.size() && free(listed[chosen])) return listed[chosen];
	const Spot* best = nullptr;
	float nearest = 0;
	for (const Spot& p : listed) {
		const float d = (p.x - army.x) * (p.x - army.x) + (p.z - army.z) * (p.z - army.z);
		if (free(p) && (best == nullptr || d < nearest)) { best = &p; nearest = d; }
	}
	return best != nullptr ? *best : Spot{army.x + SEAT_GAP * static_cast<float>(nth), army.z};
}

} // namespace KT1::Core::MatchStart

#endif
