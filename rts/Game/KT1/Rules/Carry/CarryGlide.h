/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Carry: the boarding glide's door for the engine's transportee update (A13 13-069). With no Carry rule running,
// or a cargo not gliding, `attach` is left as it is.

#ifndef KT1_CARRY_GLIDE_H
#define KT1_CARRY_GLIDE_H

#include <cstdint>
#include "System/float3.h"

namespace KT1::CarryGlide {
void At(int32_t unit, float3& attach);
}

#endif
