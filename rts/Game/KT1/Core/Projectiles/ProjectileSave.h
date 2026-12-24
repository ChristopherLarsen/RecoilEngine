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

constexpr uint32_t SAVE_VERSION = 9;   // DESIGN: bump when what SaveProjectiles writes changes (3: launchDist/terminal, 07-018; 4: a flight's own turn; 5: askAt, endAt; 6: lostAt; 7: a flight's own acceleration; 8: a flight script's leg; 9: the top speed it has set)
constexpr uint32_t MIN_SAVE_VERSION = 6;   // DESIGN: the oldest read: its shots gain speed as their def says

// 01-039: CREG keeps createMe and deleteMe, but not the draw index.
// Even effects due to retire on the next frame need a matching entry
// for RenderProjectileDestroyed. Only new effects register themselves.
template<class Effects, class Bind>
void RestoreDrawEntries(Effects& effects, Bind bind) {
	for (std::size_t i = 0; i < effects.size(); ++i) {
		auto* effect = effects[i];
		if (effect && !effect->createMe) bind(effect);
	}
}

void SaveProjectiles(const ProjectileState& state, Registry::Writer& w);
bool LoadProjectiles(ProjectileState& state, Registry::Reader& r, uint32_t version = SAVE_VERSION);

} // namespace KT1::Core::Projectiles

#endif
