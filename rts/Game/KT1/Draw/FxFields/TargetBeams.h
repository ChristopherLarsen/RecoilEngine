/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <cstdint>
#include <vector>

namespace KT1 {
// KT1 port 06-046: draws targeting beams for weapons with customParams target_beam (world phase).
void DrawTargetBeams(const std::vector<uint8_t>& beamDefs);
std::vector<uint8_t> TargetBeamDefs();   // by unit def id: 1 where one of its weapons has the parameter
}
