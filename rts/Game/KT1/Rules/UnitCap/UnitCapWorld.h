/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#ifndef KT1_RULE_UNIT_CAP_WORLD_H
#define KT1_RULE_UNIT_CAP_WORLD_H

#include "Game/KT1/Core/UnitCap/UnitCapCore.h"

namespace KT1::UnitCapWorld {

void PublishTeam(int team, const char* key, float value);
float ScoreValue(int team, const char* key);
bool ScoreClosed(int team);             // PARITY:MR3 a beaten army's score stands still by now
void WaitFlag(int producer, int value);
int WaitFlagOf(int producer);           // the producer's mch_cap_wait now (0 when none)
bool MobileBuilder(int producer);       // a builder that is not a factory (its refused order stays in its queue)
void Restore(int producer, const Core::UnitCap::Wait& wait);
// LuaSyncedRead::AreTeamsAllied consumes the arguments from the end of the stack.
bool LuaAllied(int from, int to);

}  // namespace KT1::UnitCapWorld

#endif
