/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 MatchStats: what the score screen asks the statistics recorder (18-027): the per-class counts over time. The rule
// class takes the name MatchStats: this namespace has another one.

#ifndef KT1_MATCHSTATS_API_H
#define KT1_MATCHSTATS_API_H

#include <cstdint>
#include <vector>

namespace KT1::MatchStatsApi {

// the team's samples (Core/MatchStats/StatsState.h State::series); false: the recorder is not running or has none
bool ClassSeries(int32_t team, std::vector<int32_t>& out);

} // namespace KT1::MatchStatsApi

#endif
