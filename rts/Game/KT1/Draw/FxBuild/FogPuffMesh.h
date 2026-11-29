/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild: the shape of a fog death puff (LUA-FREE D15; gfx_fog_death_puff.lua Core and Rim): a level disc, full
// strength out to a share of its radius, fading to nothing at the rim, as triangles. It is drawn "what is there plus its
// own brightness times the colour" (blend DST_COLOR, ONE). Engine-free.

#ifndef KT1_FOG_PUFF_MESH_H
#define KT1_FOG_PUFF_MESH_H

#include <cstdint>
#include <vector>

#include "Game/KT1/Draw/FxBuild/FogPuff.h"
#include "Game/KT1/Draw/FxBuild/ReclaimStream.h"

namespace KT1::FxBuild {

namespace PuffShape {
constexpr float CORE = 0.6f;                 // DESIGN: gfx_fog_death_puff.lua, full strength out to this share
constexpr float TURN = 6.28318530717958647692f;     // DESIGN: a full turn
constexpr int32_t SEGMENT_VERTICES = 9;      // DESIGN: the core's triangle and the rim's two
}

// the puff's triangles, appended to `out`
void PuffTriangles(const Puff& puff, const FogPuffConfig& c, std::vector<ReclaimVertex>& out);

} // namespace KT1::FxBuild

#endif
