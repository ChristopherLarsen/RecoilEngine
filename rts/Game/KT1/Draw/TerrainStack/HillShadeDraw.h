/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The hills' own shade on the card (Core/TerrainTypes/HillShade.h; docs/fx/SHADOWS.md in the game). One texture, unit UNIT,
// read by the ground (terrain_stack*.frag), the ground marks, the water, the models and the shading picture under the
// minimap. While it is on, the ground is left out of the live shadow map: that map then holds units, buildings and props
// only, and a hill's shade is the same picture before and after the zoom step where the live shadows stop.
// Draw only: reads the unsynced heights, writes no sim state.
#pragma once

struct SRectangle;
namespace Shader { struct IProgramObject; }

namespace KT1::HillShade {

constexpr int UNIT = 28;     // DESIGN: the next unit after TerrainStack's (TerrainStack.h)

void GroundReady(bool ready);                 // the ground's shader reads the shade (TerrainStack); without it all stays as before
bool On();                                    // in use now
void Changed(const SRectangle& corners);      // the drawn ground changed (ReadMap::UpdateDraw)
void Update();                                // once a drawn frame: the whole map the first time, later only changed ground
void Kill();
enum class Reads { Air, Ground };     // the shade's height in the air (models, water), or over the ground (the ground itself)
// sets kt1HillTex and kt1Hill of an enabled program and binds the texture; density: how dark a full shadow is there
void Bind(Shader::IProgramObject* program, float density, Reads reads);

} // namespace KT1::HillShade
