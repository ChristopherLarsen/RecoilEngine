/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 GroundShade: the disc's trigonometry in the engine (ShadeTrig.h).

#include "Game/KT1/Draw/GroundShade/ShadeTrig.h"

#include "System/SpringMath.h"

namespace KT1::GroundShade {

float DiscCos(float radians) { return math::cos(radians); }
float DiscSin(float radians) { return math::sin(radians); }

} // namespace KT1::GroundShade
