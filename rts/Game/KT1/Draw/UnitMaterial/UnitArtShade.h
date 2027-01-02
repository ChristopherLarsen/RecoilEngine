/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UNITDRAW D06b: our unit shading in the engine's instanced model pass. The stock hooks ("// KT1 hook: D06b" in
// UnitDrawer.cpp and the two ModelProg*GL4 shaders) are the GL4 unit drawer's opaque loop only: for each texture batch it
// asks for the batch's normal map on texture unit 6 and the shader switch, and gives both back after the loop. Off, they
// are two flag writes. A definition counts as shaded only while that loop is seen to run (the GL4 drawer is the one in
// use) and its texture batch passed the table; the engine then asks plain shadows for it, and the gadget takes its
// material off. The water's reflection and refraction passes shade ours too: the stock shading reads texture 2 alpha, our
// metalness, as a cut-out, so a ship's mirror image lost its walls and kept its dark metal parts as black patches.

#ifndef KT1_DRAW_UNIT_ART_SHADE_H
#define KT1_DRAW_UNIT_ART_SHADE_H

#include "Game/KT1/Core/UnitMaterial/BuildLook.h"
#include "Game/KT1/Core/UnitMaterial/PadLowering.h"
#include "Game/KT1/Core/UnitMaterial/WorldPose.h"

#include <array>

class CUnit;

namespace Shader { struct IProgramObject; }

namespace KT1::UnitArtShade {

constexpr int NORMAL_UNIT = 6;    // DESIGN: the stock model pass binds units 0 to 5 (5: the specular cube map)

// the owning system, once per drawn frame before the world; the first switch-on makes the table and loads the normal maps
void SetOn(bool on);
// FxBuild supplies its effect switch after SetOn in Genesis, before the opaque draw.
void SetConstruction(bool on);
// how each race's units look while they are built, by FactionTeamColor::Faction (0: none)
using RaceLooks = std::array<Core::UnitMaterial::BuildLook, 5>;
void SetBuildLooks(const RaceLooks& looks);
// Scaffold also for a unit that is whole and while the build effects are off
Core::UnitMaterial::BuildLook BuildLookOf(const CUnit* unit);
Core::UnitMaterial::BuildLook BuildLookOfDef(int unitDefID);
// what the model shader needs to know about a unit under construction; empty: whole
Core::UnitMaterial::BuildLayer BuildLayerOf(const CUnit* unit);
// a new game: forget the table
void Reset();

// Set once per game, independent of the shading path. Only the two render
// transforms are scaled; both animation samples retain the same world origin.
void InitModelScales();
float ModelScale(const CUnit* unit);
// L019: how far above its place a Hadean factory's product is drawn at the last step and at this one (below 0: a unit that rises
// from the fire, BuildLook.h); once a step per unit
Core::UnitMaterial::LiftSamples PadLiftOf(const CUnit* unit);
void DrawLocalModel(const CUnit* unit);

template<typename T>
inline auto CurrentWorld(const T* object) {
	return Core::UnitMaterial::CurrentWorldPose<CUnit>(object);
}

template<typename T, typename Pose>
inline void ScaleWorld(const T*, Pose&, Pose&) {} // features

template<typename Pose>
inline void ScaleWorld(const CUnit* unit, Pose& prev, Pose& curr) {
	const float scale = ModelScale(unit);
	prev.s *= scale;
	curr.s *= scale;
	const auto lift = PadLiftOf(unit);
	prev.t.y += lift.prev;
	curr.t.y += lift.now;
}

// the engine shades this definition now
bool Shades(int unitDefID);

// the GL4 drawer's loop over the texture types ran this frame, also when no type has a unit in view
void Seen();

// shader: the bound GL4 model program. A batch that is not ours switches the shading off for itself. True: it is ours
// (its units are submitted whole, under construction too, as the Lua material drew them).
bool BindType(Shader::IProgramObject* shader, int modelType, int textureType);
void End(Shader::IProgramObject* shader);

} // namespace KT1::UnitArtShade

#endif
