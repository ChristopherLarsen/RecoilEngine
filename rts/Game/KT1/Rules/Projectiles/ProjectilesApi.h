/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles: the calls native rules make on a flight.

#ifndef KT1_RULES_PROJECTILES_API_H
#define KT1_RULES_PROJECTILES_API_H

#include <cstdint>

namespace KT1::ProjectilesApi {

bool SetAim(int32_t projectile, int32_t unit);              // false: no flight
bool SetAimAt(int32_t projectile, const float (&pos)[3]);
bool AimPoint(int32_t projectile, float (&pos)[3]);         // where it flies to now; false: no flight, or no aim
bool SetWeave(int32_t projectile, float amplitude, int32_t everySteps);
bool SetZigZagAmplitude(int32_t projectile, float amplitude);   // elmos
bool SetZigZagInterval(int32_t projectile, int32_t everySteps); // steps; 0 disables the weave
bool SetTurn(int32_t projectile, float radiansPerStep);     // its own turn rate from now on; a climb it was in ends
bool Release(int32_t projectile);                           // it flies on by the engine alone: no steering, no launch rule; false: no flight
bool Slowing(int32_t projectile);                           // it lost its target and slows to a stop
bool Steers(int32_t projectile);                            // the rule sets its heading and speed

} // namespace KT1::ProjectilesApi

#endif
