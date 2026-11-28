/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Draw/GroundShade/ShadeTrig.h for the engine-free tests, which do not link the engine's maths.

#include "Game/KT1/Draw/GroundShade/ShadeTrig.h"

#include <cmath>

namespace KT1::GroundShade {

float DiscCos(float radians) { return std::cos(radians); }
float DiscSin(float radians) { return std::sin(radians); }

} // namespace KT1::GroundShade
