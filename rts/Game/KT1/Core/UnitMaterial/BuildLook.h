/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// How a race's units and buildings look while they are built (owner 2027-01-01). Drawn only: nothing moves in the match.
//   Rise:   the finished unit comes up out of a pool of fire, top first, glowing where it leaves the fire (Hadean)
//   Pour:   it is filled from below and cools; above the glowing edge only its outline shows (The Grey)
//   Blocks: it comes together from pieces (Arachnid)
//   Frame:  a steel lattice rises first, then plates are welded on from the foot up (Human)
// Engine-free. ModelVertProgGL4.glsl reads the coded layer, UnitArtShade.cpp lowers the drawn place.
#ifndef KT1_CORE_UNIT_MATERIAL_BUILD_LOOK_H
#define KT1_CORE_UNIT_MATERIAL_BUILD_LOOK_H

#include <algorithm>

#include "Game/KT1/Core/UnitMaterial/BuildLayer.h"

namespace KT1::Core::UnitMaterial {

enum class BuildLook : int { Scaffold = 0, Rise = 1, Pour = 2, Blocks = 3, Frame = 4, Count };
constexpr float LOOK_STEP = 2.0f;      // DESIGN: the share left is 0..1, so twice the look can be added to it
constexpr float RISE_UNDER = 0.4f;     // DESIGN: elmos the top lies under the fire before the work begins

// The fire lies on the water for what floats: how far that is over the unit's own place. 0 on land and for what stands on the sea floor.
inline float FireOver(float posY, float top) {
	return posY < 0.0f && -posY < 0.8f * top ? -posY : 0.0f;   // DESIGN
}

// how far under its place a rising unit is drawn
inline float Sunk(float built, float top, float fire) {
	if (!(built < 1.0f)) return 0.0f;
	return (1.0f - std::max(built, 0.0f)) * std::max(top - fire + RISE_UNDER, 0.0f);
}

// what is under the fire is not drawn. Near the end that edge sinks to the model's own foot, so a hull is whole when it is done
inline BuildLayer RiseLayer(float built, float sunk, float low, float top, float fire) {
	if (!(built < 1.0f) || !(top > 0.0f)) return {};
	const float t = std::clamp((built - 0.92f) / 0.08f, 0.0f, 1.0f), free = t * t * (3.0f - 2.0f * t);   // DESIGN
	const float foot = std::min(low, 0.0f);
	return {LOOK_STEP * static_cast<float>(BuildLook::Rise) + 1.0f - std::max(built, 0.0f), sunk + fire + (foot - fire) * free, 1.0f / top};
}

// the glowing edge of a poured unit, as a share of its height; a little ahead at the end, so the top is closed before it is done
inline float PourEdge(float built) { return built * 1.10f - 0.03f; }   // DESIGN; ModelFragProgGL4.glsl has the same

// how high the plates of a framed unit are, as a share of its height
inline float PlateEdge(float built) { return built * 1.12f - 0.02f; }   // DESIGN; kt1Framed in the shaders has the same

// Pour, Blocks and Frame: the look, the share left and the height counted from foot to top
inline BuildLayer LookLayer(BuildLook look, float built, float low, float top) {
	if (!(built < 1.0f) || !(top > low)) return {};
	return {LOOK_STEP * static_cast<float>(look) + 1.0f - std::max(built, 0.0f), low, 1.0f / (top - low)};
}

} // namespace KT1::Core::UnitMaterial
#endif
