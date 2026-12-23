/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: Core/Common/SyncMath.h with the engine's own maths (streflop), as every synced caller outside Core takes it.

#include "Game/KT1/Core/Common/SyncMath.h"

#include "System/SpringMath.h"

namespace KT1::Core::SyncMath {

float Sin(float radians) { return math::sin(radians); }
float Cos(float radians) { return math::cos(radians); }
float Asin(float x) { return math::asin(x); }
float Acos(float x) { return math::acos(x); }
float Atan2(float y, float x) { return math::atan2(y, x); }

} // namespace KT1::Core::SyncMath
