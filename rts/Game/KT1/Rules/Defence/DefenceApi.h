/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Defence: a unit's missile defence guns, which the silo rule fires at a silo's missiles (CMB-015 R2).

#ifndef KT1_RULES_DEFENCE_API_H
#define KT1_RULES_DEFENCE_API_H

#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Defence/DefenceState.h"

namespace KT1::DefenceApi {

bool Active();
int32_t AbmReady(int32_t unit);              // the step its first gun is ready at
bool AbmLooks(int32_t unit, int32_t step);   // one of its guns looks for a target
bool AbmOff(int32_t unit, int32_t step);     // its missile guns are off for the reload: it takes no other missile
bool AbmLetsGo(int32_t unit, int32_t step);  // ... and let go of the one they have
// every gun that is ready shoots at a missile that is at `at`: how many shots the caller has to fly. A gun that throws a flare has
// launched it: it is not counted
int32_t FireAbm(int32_t unit, int32_t step, int32_t period, const float (&at)[3]);
std::vector<Core::Defence::FlareAt> Flares();                    // those in flight, ascending projectile id
void SetDrawn(const std::vector<Core::Defence::FlareAt>& flares);   // their counts, once the caller's missiles are drawn too
bool Aims(int32_t unit);                     // one of its missile guns has a missile in flight as its target

} // namespace KT1::DefenceApi

#endif
