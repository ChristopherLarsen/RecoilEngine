/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface: the HUD profile's file (kind "hud" of profile_migrate.lua; Core/Front/Profile.h).

#ifndef KT1_UI_HUD_PROFILE_H
#define KT1_UI_HUD_PROFILE_H

#include "Game/KT1/Core/Front/Profile.h"

namespace KT1::HudProfile {

struct Stored {
	Core::Front::Profile profile;
	std::string message;     // what the player is told, empty: nothing
};
Stored Load();
void Save(const Core::Front::Value& data);

} // namespace KT1::HudProfile

#endif
