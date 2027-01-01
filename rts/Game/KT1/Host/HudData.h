/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: the game's data tables and texts for the native HUD panels (gamedata/gen_data.lua, LuaUI/lib/i18n.lua).

#ifndef KT1_HOST_HUD_DATA_H
#define KT1_HOST_HUD_DATA_H

#include "Game/KT1/Core/HudKit/Strings.h"
#include "Game/KT1/Data/Json.h"

#include <utility>
#include <vector>

namespace KT1::HudData {

bool TableText(const std::string& name, std::string& out);   // the file of the match's set, else the common one; false: none
const Data::Node* Table(const std::string& name);   // "gamedata/cmd_values"; null: the build has no such table
const Data::Node& Combat();                         // gamedata/cmb_values.lua's table of the match's data set
std::string T(const std::string& key, const Core::HudKit::TextArgs& args = {});
std::string Plain(const std::string& key);           // the text as it is; empty: no language file has the key
std::string UnitText(const std::string& def, const char* field);   // strings/units_<lang>: "name", "class", "role"; empty: none
std::string WeaponText(const std::string& def);   // strings/weapons_<lang> of the match's set: what the cards call it; empty: none
std::string UnitName(const std::string& def, const std::string& title);   // its own name; none: the title, which only says its kind
std::string CallSignLine(const std::string& def);                   // ready markup, the red placeholder where it has none
// the damage multipliers of an armour class, by damage type; an unknown class reads as "unassigned"
std::vector<std::pair<std::string, float>> ArmourMults(const std::string& armour);

} // namespace KT1::HudData

#endif
