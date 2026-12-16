/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 VisionFog: FogRules.h.
// KT1 engine-free

#include "Game/KT1/Draw/VisionOverlay/FogRules.h"

namespace KT1::VisionFog {
namespace {

constexpr float MAP_UNIT = 8.0f;          // REQ OUT-0001: elmos per map unit
constexpr float DEFAULT_VISION = 10.0f;   // PARITY R2-MEASURED O9: a vision-0 structure's circle, map units

} // namespace

float GroundLevel(bool insideCircle) { return insideCircle ? 1.0f : FOG; }
float GhostDim(bool insideCircle, bool fogOn) { return fogOn ? GroundLevel(insideCircle) : 1.0f; }

float VisionElmos(bool hasParam, float paramUnits, float sightElmos, bool fake) {
	if (fake) return 0.0f;
	const float units = hasParam ? paramUnits : sightElmos / MAP_UNIT;
	return (units > 0.0f ? units : DEFAULT_VISION) * MAP_UNIT;
}

float CircleElmos(float visionElmos, bool flies, bool landed, float landedShare, float live) {
	if (live >= 0.0f) return live;
	return flies && landed ? visionElmos * landedShare : visionElmos;
}

bool LeavesGhost(const GhostFacts& f) { return f.immobile && !f.canMove && !f.fake && !f.friendly; }

} // namespace KT1::VisionFog
