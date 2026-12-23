/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <cstdint>

namespace KT1::VisionPointsApi {
// sight of radius r (map units) for team at x, z (elmos) for seconds, made at the rule's next step; safe in any call-in
void Leave(int32_t team, float x, float z, float r, float seconds);
} // namespace KT1::VisionPointsApi
