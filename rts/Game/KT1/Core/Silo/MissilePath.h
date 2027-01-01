/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the path of a silo missile (SPC-004 R2, SPC-002 R1): out of the tube, up, along and down, at its own speed. Worked out
// once, in the vertical plane from the launcher to the target, a point every tenth of a second. No engine include.

#ifndef KT1_CORE_SILO_MISSILE_PATH_H
#define KT1_CORE_SILO_MISSILE_PATH_H

#include "Game/KT1/Core/Silo/SiloState.h"

namespace KT1::Core::Silo {

constexpr float PATH_STEP_S = 0.1f;        // PARITY:faf-re Projectile.cpp: the original's step
constexpr int32_t PATH_STEPS_MOST = 1500;  // DESIGN: a path that never arrives ends here (150 s)

struct Trig { SinFn sine = nullptr, cosine = nullptr; float (*atan2)(float, float) = nullptr; };   // handed in: synced positions never call libm

// Fills m.way, m.up, m.dist and m.hitFrame from its start (sx, sy, sz), target (x, y, z) and launchFrame. False, and the
// missile unchanged: the def has no flight values (it then flies the straight line at the shared speed).
// random: 0 to 1, for the def's spreads (a missile's own launch and climb); none, or no spread: every missile the same, nothing drawn
bool Route(Missile& m, const Def& d, const Trig& trig, float fps, float mu, RandomFn random = nullptr);
// it leaves its tube, which its launcher has moved to (x, y, z) since the order: it starts there. Its times stay as told at the order
void Leave(Missile& m, float x, float y, float z, float mu);
// a missile sent another way in flight (redirected, split): straight on from height `from` to its new target until hitFrame
void Straight(Missile& m, float from, float fps);
// ground share of the way (0 at launch, 1 at the target; a little more when it flies past and comes back) and height, elmos
float WayAt(const Missile& m, int32_t f, float fps);
std::optional<float> HeightAt(const Missile& m, int32_t f, float fps);

} // namespace KT1::Core::Silo

#endif
