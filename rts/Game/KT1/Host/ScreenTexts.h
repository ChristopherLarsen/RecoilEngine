/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: where the interface wrote over the world this frame, so that one text keeps clear of another. Screen pixels, y up.
#pragma once

#include "Game/KT1/Core/HudSelect/UnitLabels.h"

#include <unordered_map>
#include <vector>

namespace KT1::ScreenTexts {

inline std::vector<Core::HudSelect::Labels::Area> times;   // the times at orders and building sites (UI/HudOrderLines)
inline std::unordered_map<int, float> nameTops;            // unit: top of its player's name over the unit's place (UI/HudOverlays)

} // namespace KT1::ScreenTexts
