/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UNITDRAW D06b: our unit shading in the engine's instanced model pass. The stock hooks ("// KT1 hook: D06b" in
// UnitDrawer.cpp and the two ModelProg*GL4 shaders) are the GL4 unit drawer's opaque loop only: for each texture batch it
// asks for the batch's normal map on texture unit 6 and the shader switch, and gives both back after the loop. Off, they
// are one flag test.

#ifndef KT1_DRAW_UNIT_ART_SHADE_H
#define KT1_DRAW_UNIT_ART_SHADE_H

namespace Shader { struct IProgramObject; }

namespace KT1::UnitArtShade {

constexpr int NORMAL_UNIT = 6;    // DESIGN: the stock model pass binds units 0 to 5 (5: the specular cube map)

// the owning system, once per drawn frame before the world; the first switch-on makes the table and loads the normal maps
void SetOn(bool on);
// a new game: forget the table
void Reset();

// shader: the bound GL4 model program. A batch that is not ours switches the shading off for itself.
void BindType(Shader::IProgramObject* shader, int modelType, int textureType);
void End(Shader::IProgramObject* shader);

} // namespace KT1::UnitArtShade

#endif
