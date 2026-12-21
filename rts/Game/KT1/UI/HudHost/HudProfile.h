/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface: the HUD profile's file (kind "hud" of profile_migrate.lua; Core/Front/Profile.h).

#ifndef KT1_UI_HUD_PROFILE_H
#define KT1_UI_HUD_PROFILE_H

#include "Game/KT1/Core/Front/Profile.h"

#include <string>
#include <vector>

namespace KT1::HudProfile {

struct Stored {
	Core::Front::Profile profile;
	std::string message;     // what the player is told, empty: nothing
};
Stored Load();                 // the active player's file
bool Flag(const char* key);    // a true/false setting as last saved
bool LoadingTips();            // the loading screen's tips, as last saved: shown until switched off
// player profiles: each has its own settings folder; the first one, "", is the settings file there always was
std::string Active();
std::vector<std::string> Names();             // without the first one
bool Usable(const std::string& name);         // letters, digits, spaces, - and _
bool Use(const std::string& name);            // from the next load on
bool Create(const std::string& name);
bool Remove(const std::string& name);         // never the first one or the active one
std::string File();                           // the active file, including during a menu reload
void Save(const Core::Front::Value& data);

} // namespace KT1::HudProfile

#endif
