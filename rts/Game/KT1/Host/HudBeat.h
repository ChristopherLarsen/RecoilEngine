/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <cstdint>
#include <optional>

namespace KT1::HudKit {

// KT1HudBeat: the beat of this drawn frame (Core/HudKit/Beat.h). None: the switch is off, every part keeps its own time.
std::optional<int64_t> Beat();

}
