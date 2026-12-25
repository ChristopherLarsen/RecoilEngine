/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: units, sight and engine sounds for the native sound manager, with the Spring call-outs' own disclosure.

#ifndef KT1_HOST_SOUND_READS_H
#define KT1_HOST_SOUND_READS_H

#include <optional>
#include <string>
#include <vector>

#include "Game/KT1/Audio/Sounds/Classify.h"

namespace KT1::SoundReads {

struct At { float x = 0.0f, y = 0.0f, z = 0.0f; };
struct UnitAt { int def = 0, team = -1; At at; float build = 1.0f; bool audible = false, inSight = false; const char* layer = ""; bool removed = false; };   // def 0: the viewer does not know it; layer: "land", "water", "sub", "seabed", empty: none; removed: reclaimed or taken away, not killed
std::optional<UnitAt> Unit(int id);                        // a unit the viewer sees or has on radar
struct Kind { bool alive = false; int def = -1; };
Kind KindOf(int id);                                       // alive: as HudUnits::Valid; def: as Unit(id) says, -1 where it says nothing
bool InLos(const At& at);                                  // of the viewer's ally team; under water by its water vision
std::optional<Audio::Rules::UnitFacts> Facts(int def);
std::optional<Audio::Rules::WeaponFacts> Weapon(int def);
bool Play(const std::string& item, float volume, const std::optional<At>& at, const std::string& channel);   // false: refused
void PlaySelect(int unit);                                 // the definition's own click sound (sounds.select), at the unit
void PauseMatch(bool paused);                            // leaves the UI channel running
int Random(int n);                                         // 0 to n - 1, the interface's own
int ConfigInt(const std::string& key, int def);
void SetConfigInt(const std::string& key, int value);
// the first of these units that is the team's finished command unit with the manual shot; ready: it may fire now (not
// stunned, carried or arriving, and its button not paused). unit -1: none
struct ShotUnit { int unit = -1; bool ready = false; };
ShotUnit SelectedShotUnit(int team, const std::vector<int>& selected);
std::string MapName();                                     // Game.mapName

} // namespace KT1::SoundReads

#endif
