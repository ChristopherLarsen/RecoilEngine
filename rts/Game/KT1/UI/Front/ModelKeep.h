/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 launch speed: while the player is in the skirmish setup, mount the picked map and load its prop models in
// small slices per frame. Launch keeps the model loader, the model VAO and the unit textures across the reload,
// so the match skips "Finalizing Models" for everything already loaded here.

#ifndef KT1_UI_FRONT_MODEL_KEEP_H
#define KT1_UI_FRONT_MODEL_KEEP_H

#include <string>

namespace KT1::Front::ModelKeep {

void Prepare(const std::string& map);     // start loading this map's models; a repeat call for the same map does nothing
bool Tick();                              // load a slice; true when the percent changed, and once for a map with nothing to load
int Percent();                            // 0 to 100 for the prepared map
bool Ready(const std::string& map);       // the map is prepared and all its models are loaded
void Arm(const std::string& map);         // Launch: keep the models across the coming reload when the map is ready

bool TakeKeep();                          // WorldDrawer::Kill: true once when armed (the kill is skipped)
bool Kept();                              // WorldDrawer::InitPre: true once after a kept reload (the init is skipped)

} // namespace KT1::Front::ModelKeep

#endif
