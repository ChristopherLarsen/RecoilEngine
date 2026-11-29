/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild: what the system's two drawing files share (FxBuildDraw.cpp, SiteGhostDraw.cpp; LUA-FREE D15): the camera
// on the fixed matrix stacks, as an unsynced gadget's DrawWorld has them, and coloured vertices through the engine's
// render buffer.

#ifndef KT1_FX_BUILD_GL_H
#define KT1_FX_BUILD_GL_H

#include <cstdint>
#include <span>

#include "Game/KT1/Draw/FxBuild/ReclaimStream.h"

namespace KT1::FxBuild {

// loads the camera's projection and view while it lives (matrix mode modelview), then puts both stacks back
class WorldMatrices {
public:
	WorldMatrices();
	~WorldMatrices();
	WorldMatrices(const WorldMatrices&) = delete;
	WorldMatrices& operator=(const WorldMatrices&) = delete;
};

// the vertices as `mode` (triangles or lines) in the caller's GL state; the matrices must be loaded
void DrawColoured(std::span<const ReclaimVertex> vertices, uint32_t mode);

} // namespace KT1::FxBuild

#endif
