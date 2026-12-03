/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the engine's displays, window and graphics settings for the Options and first-run screens
// (code/LuaUI/lib/display.lua Engine, lib/gfx_presets.lua Engine and Hardware).

#ifndef KT1_UI_FRONT_VIDEO_H
#define KT1_UI_FRONT_VIDEO_H

#include "Game/KT1/Core/Front/Displays.h"
#include "Game/KT1/Core/Front/Presets.h"

namespace KT1::Front::Video {

int Int(const char* key, int def);
void SetInt(const std::string& key, int value);
void Command(const std::string& command);

const Core::Front::Presets& Presets();
Core::Front::Hardware Hardware();
Core::Front::Displays Displays();
Core::Front::WindowState Window(const Core::Front::Displays& displays);

std::string Hint();                                // the frame-rate step-down lowered settings: the preset below; "": it did not

using Keys = std::vector<std::pair<std::string, int>>;
Keys Capture();                                    // the window's settings, to write back
void Write(const Keys& keys);                      // the engine applies them on its next frame
// "" or 0: as it is now. Returns the plan for the log
Core::Front::WindowPlan Apply(const std::string& mode, int display, const std::string& size);

} // namespace KT1::Front::Video

#endif
