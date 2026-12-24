/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 MatchStats: what the score screen asks the statistics recorder (18-027): the per-class counts over time. The rule
// class takes the name MatchStats: this namespace has another one.

#ifndef KT1_MATCHSTATS_API_H
#define KT1_MATCHSTATS_API_H

#include <cstdint>
#include <vector>

class CUnit;
namespace KT1::Core::MatchStats { struct Fighting; }

namespace KT1::MatchStatsApi {

// A copy for a single archived frame. Old saves need not have this sample.
bool FightingAt(int32_t team, int32_t frame, Core::MatchStats::Fighting& out);

// the team's samples (Core/MatchStats/StatsState.h State::series); false: the recorder is not running or has none
bool ClassSeries(int32_t team, std::vector<int32_t>& out);

// MR3: the army a dying unit is given to. `attackerTeam`: the death event's, below 0 for none; then the killer of the carrier it is in,
// or the killing hit of an aircraft that has fallen. PARITY: faf-re unit/core/Unit.cpp Unit::Kill credits at the hit. -1: nobody
int32_t KillerOf(const CUnit& unit, int32_t attackerTeam);

} // namespace KT1::MatchStatsApi

#endif
