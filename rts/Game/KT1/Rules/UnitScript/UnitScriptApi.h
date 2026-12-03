/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: what the native unit scripts and other systems ask the rule (KT1UnitScript.cpp).

#ifndef KT1_RULES_UNITSCRIPT_API_H
#define KT1_RULES_UNITSCRIPT_API_H

#include <cstdint>

#include "Game/KT1/Rules/UnitAnim/UnitAnimConfig.h"

namespace KT1::UnitScripts {

bool On();                            // the engine makes the unit scripts
const UnitAnimConfig& Config();
int TickMs();                         // the animation tick's length now
int UnitCount();                      // the units it was made from
void SetDeathPose(int32_t unit, float rx, float rz);                // the pose its death ends in
void ClearDeathPose(int32_t unit);                                   // it dies without one (its id may have been another's)
bool TakeDeathPose(int32_t unit, float& rx, float& rz);             // once; false: none

} // namespace KT1::UnitScripts

#endif
