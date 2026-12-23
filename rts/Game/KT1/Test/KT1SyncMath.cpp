/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core tests: Core/Common/SyncMath.h without the engine, from the C library.

#include "Game/KT1/Core/Common/SyncMath.h"

#include <cmath>

namespace KT1::Core::SyncMath {

float Sin(float radians) { return std::sin(radians); }
float Cos(float radians) { return std::cos(radians); }
float Asin(float x) { return std::asin(x); }
float Acos(float x) { return std::acos(x); }
float Atan2(float y, float x) { return std::atan2(y, x); }

} // namespace KT1::Core::SyncMath
