/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxGuard: the frame rate guard's state for the other draw systems and the panel that answers Lua.

#ifndef KT1_DRAW_FX_GUARD_H
#define KT1_DRAW_FX_GUARD_H

#include <optional>
#include <string>
#include <vector>

namespace KT1::FxGuard {

bool Running();                                  // false: a Lua guard (or none) decides
bool Limiting();
std::optional<float> Average();
void Force(std::optional<float> average);        // dev runs
void Refresh();                                  // read the switches now
std::vector<std::string> Steps();                // the step-down's steps taken
std::string Suggest();                           // the preset below the player's; "": none

} // namespace KT1::FxGuard

#endif
