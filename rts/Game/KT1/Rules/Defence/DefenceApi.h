/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Defence: a unit's missile defence guns, which the silo rule fires at a silo's missiles (CMB-015 R2).

#ifndef KT1_RULES_DEFENCE_API_H
#define KT1_RULES_DEFENCE_API_H

#include <cstdint>

namespace KT1::DefenceApi {

bool Active();
int32_t AbmReady(int32_t unit);              // the step its first gun is ready at
bool AbmLooks(int32_t unit, int32_t step);   // one of its guns looks for a target
bool AbmOff(int32_t unit, int32_t step);     // its missile guns are off for the reload: it holds no missile
int32_t FireAbm(int32_t unit, int32_t step, int32_t period);   // every gun that is ready shoots: how many did
bool Aims(int32_t unit);                     // one of its missile guns has a missile in flight as its target

} // namespace KT1::DefenceApi

#endif
