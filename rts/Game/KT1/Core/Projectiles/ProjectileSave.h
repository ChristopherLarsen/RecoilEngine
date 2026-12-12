/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core: what a saved game keeps (LUA-FREE H06 pattern). No engine include.
//
// Saved: every flight, the pass lists, the passes and pins by unit and the units' own collision flags. Not saved: the specs and
// values (rebuilt at Start). Refused: ids out of order, a flight of a def without one, a count below 1, a cut chunk.

#ifndef KT1_CORE_PROJECTILES_PROJECTILESAVE_H
#define KT1_CORE_PROJECTILES_PROJECTILESAVE_H

#include "Game/KT1/Core/Projectiles/ProjectileState.h"
#include "Game/KT1/Core/Registry/SaveLists.h"

namespace KT1::Core::Projectiles {

constexpr uint32_t SAVE_VERSION = 3;   // DESIGN: bump when what SaveProjectiles writes changes (3: launchDist/terminal, 07-018)

void SaveProjectiles(const ProjectileState& state, Registry::Writer& w);
bool LoadProjectiles(ProjectileState& state, Registry::Reader& r);

} // namespace KT1::Core::Projectiles

#endif
