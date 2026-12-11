/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Rules: what the match rules read of the game: mod options, the game's data tables of the match's data set, players. Synced: every client
// plays the same archives and options, so every client reads the same.

#ifndef KT1_RULES_COMMON_MATCHFACTS_H
#define KT1_RULES_COMMON_MATCHFACTS_H

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "Game/KT1/Core/Placement/DepositCells.h"
#include "Game/KT1/Data/Json.h"

namespace KT1::MatchFacts {

std::string Option(const std::string& key);                     // a mod option, "": not given
std::optional<std::string> Given(const std::string& key);       // match_options.lua Raw: the key, else opt_<key>; an empty one is not given
bool SetupMenu();                                               // the setup screen: no armies
bool Design();                                                  // gamedata/data_source.lua
std::optional<Data::Node> Table(const std::string& name);       // "gamedata/cmd_values": the data set's file, else the common one
const Data::Node* At(const Data::Node* n, const char* key);     // an object's entry; nullptr: none, or n is nullptr
float Number(const Data::Node* n, float none);
float Number(const Data::Node* n, const char* key, float none);
std::string Text(const Data::Node* n, const char* key);
std::optional<float> ToNumber(const std::string& text);         // Lua's tonumber

int32_t Frames(float seconds);                                  // units_helpers.lua s_to_frames
int32_t Every(float seconds);                                   // the same, at least 1
int32_t FramesPerTick();

struct Sender { bool known = false, spectator = true; int32_t team = -1; std::string name; };   // DESIGN: no such player, or a replay's viewer
Sender Player(int32_t id);                                      // GetPlayerInfo
std::vector<Core::Placement::Deposit> MapPoints();             // the running map's resource points (map_resource_points.lua)
std::vector<Core::Placement::Deposit> MapHydroPoints();        // the map's hydrocarbon spots; empty on a map without any
float DepositCell();                                            // gamedata/place_values.lua cell_elmos
bool Wall(const std::string& name, const std::string& code);    // CMD-013 R6: every roster wall, and the M1 one

} // namespace KT1::MatchFacts

#endif
