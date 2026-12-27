/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The projection box of a blast mark (playtest bug 23). Engine-free.
// The stock ground decal is drawn as a box tilted to the averaged ground normal, half its diagonal tall either side of the
// ground at its middle; ground under the mark that leaves that box is cut off along the box's edges. The original lays its
// splats and decals straight down onto the terrain, whatever the ground does under them (Projectile.lua CreateSplat,
// defaultexplosions.lua CreateDecal). So a blast mark stands upright, and reaches above and below its middle far enough
// to take every height of the ground under it.

#ifndef KT1_DRAW_SCORCH_BOX_H
#define KT1_DRAW_SCORCH_BOX_H

#include <algorithm>
#include <cmath>
#include <optional>

#include "Game/KT1/Draw/Decals/DecalRequest.h"

namespace KT1::FxDecals {

constexpr int BOX_SAMPLES = 5;          // DESIGN: 5 x 5 heights over the rotated mark
constexpr float BOX_MARGIN = 8.0f;      // DESIGN: elmos past the highest and lowest sample, for ground between the samples

// Half the box's height from the ground at the mark's middle: the stock half diagonal, or more where the ground under the
// mark rises or falls further. ground(x, z) is the terrain height.
template<class Ground> float BoxHalfHeight(Ground&& ground, float x, float z, float halfX, float halfZ, float rotation = 0.0f) {
	const float mid = ground(x, z);
	const float ca = std::cos(rotation), sa = std::sin(rotation);
	float reach = 0.0f;
	for (int i = 0; i < BOX_SAMPLES; ++i) {
		for (int j = 0; j < BOX_SAMPLES; ++j) {
			const float u = -1.0f + 2.0f * i / (BOX_SAMPLES - 1), v = -1.0f + 2.0f * j / (BOX_SAMPLES - 1);
			// GroundDecalsVertProg.glsl: for a vertical box the local axes are (ca, sa) and (-sa, ca).
			const float dx = u * halfX, dz = v * halfZ;
			reach = std::max(reach, std::fabs(ground(x + ca * dx - sa * dz, z + sa * dx + ca * dz) - mid));
		}
	}
	return std::max(std::sqrt(halfX * halfX + halfZ * halfZ), reach + BOX_MARGIN);
}

// Generic impacts arrive as Weapon. Named and scripted scorches arrive as Scorch.
// Leave the engine's normal and height intact for all other ground decoration.
template<class Ground> std::optional<float> BlastBoxHeight(const DecalRequest& r, Ground&& ground) {
	if (r.kind != MarkKind::Weapon && r.kind != MarkKind::Scorch && r.kind != MarkKind::Death && r.kind != MarkKind::Crater)
		return std::nullopt;
	return BoxHalfHeight(ground, r.x, r.z, r.halfX, r.halfZ, r.rotation);
}

} // namespace KT1::FxDecals

#endif
