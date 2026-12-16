/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include "Game/KT1/Core/HudTemplates/Templates.h"

namespace KT1 {

// A copy of the active HUD profile's structure layouts for the cheat picker.
// Editing the profile later cannot change the layout under the pointer.
Core::HudTemplates::List SavedStructureTemplates();

} // namespace KT1
