/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: the match's action table and key map for native interface code (handed over by the widget, and the player's key file),
// and the native handlers of actions. The map is in force while HudInput is on (Live).

#ifndef KT1_HOST_HUD_ACTIONS_H
#define KT1_HOST_HUD_ACTIONS_H

#include "Game/KT1/Core/HudActions/KeyFile.h"

#include <functional>

namespace KT1::HudActions {

Core::HudActions::KeyMap& Map();                  // empty until HudInput has it
bool Live();
void SetLive(bool on);
Core::HudActions::FileState Load();               // the stored keys into the map; what the file said
void Save();                                      // not over a file that must be kept
std::string KeyName(const std::string& id);       // an action's first key, empty: none

// native handlers; a panel that goes off takes its own away
void Register(const std::string& id, const void* owner, std::function<void()> fn);
void Forget(const void* owner);
bool Has(const std::string& id);
bool Run(const std::string& id);                  // false: no native handler

} // namespace KT1::HudActions

#endif
