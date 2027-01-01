/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild: the ground of a building site (owner 2027-01-01): a line around the footprint that fills clockwise with the
// progress, and the pool of fire a Hadean building rises from. A unit in a factory has the pool alone, round and as large as
// itself. One instanced draw for all sites; the pattern is worked out in the shader (SiteFloor.cpp).

#ifndef KT1_SITE_FLOOR_H
#define KT1_SITE_FLOOR_H

#include <cstdint>
#include <memory>
#include <span>

#include "Game/KT1/Core/FxEvents/FxSamples.h"
#include "Game/KT1/Core/UnitMaterial/BuildLook.h"

namespace KT1 {

class FrameFacts;

namespace FxDraw { struct FxGl; }

namespace FxBuild {

struct SiteFloor {                // four vectors of four, as the shader reads them
	float x = 0.0f, z = 0.0f, halfX = 0.0f, halfZ = 0.0f;
	float y = 0.0f, tall = 0.0f, built = 0.0f, look = 0.0f;       // the height of the fire, the model's height, 0..1, BuildLook
	float sin = 0.0f, cos = 1.0f, round = 0.0f, seed = 0.0f;      // the way it is turned, 1: no line, a round pool
	float rgb[3] = {1.0f, 1.0f, 1.0f}, race = 0.0f;               // the line's colour; Core::Fx::Faction
};
static_assert(sizeof(SiteFloor) == 16 * sizeof(float));

class SiteFloorRenderer {
public:
	SiteFloorRenderer();
	~SiteFloorRenderer();
	bool Init();
	void Draw(std::span<const SiteFloor> floors, const FrameFacts& facts, float now);
	void Kill();
	static constexpr int32_t MAX = 256;                           // DESIGN: sites drawn at once
private:
	std::unique_ptr<FxDraw::FxGl> gl;
};

} // namespace FxBuild
} // namespace KT1

#endif
