/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS draw: what one renderer of FxRender.h holds on the GPU, and what the renderers share: a program, a quad
// and a buffer of instances of four-float vectors (shader locations 1 up). Included by the family's renderer files only
// (LUA-FREE D03). The helpers are in FxRender.cpp.

#ifndef KT1_FX_GL_H
#define KT1_FX_GL_H

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

#include "Game/KT1/Draw/FxCommon/FxRender.h"
#include "Rendering/GL/VAO.h"
#include "Rendering/GL/VBO.h"

namespace Shader {
struct IProgramObject;
}

namespace KT1::FxDraw {

struct FxGl {
	Shader::IProgramObject* shader = nullptr;
	std::string name;                         // the program's name in the shader handler
	std::string texture;                      // empty: an analytic look
	VAO vao;
	VBO corners{GL_ARRAY_BUFFER, false};
	VBO instances{GL_ARRAY_BUFFER, false};
	int32_t vertices = 0;                    // vertices in the shared mesh
	int32_t capacity = 0;                     // instances the buffer holds
	size_t stride = 0;                        // bytes of one instance
	bool additive = false;                    // blend ONE, ONE
	bool facing = false;                      // a body that faces the camera
	bool fresh = true;                        // nothing uploaded yet
};

// two triangles, x and y of each corner
constexpr int FX_QUAD_VERTICES = 6;           // DESIGN
constexpr float FX_QUAD[FX_QUAD_VERTICES * 2] = {-1, -1, 1, -1, 1, 1, -1, -1, 1, 1, -1, 1};
// a ribbon's: x from the first point (0) to the second (1)
constexpr float FX_STRIP[FX_QUAD_VERTICES * 2] = {0, -1, 1, -1, 1, 1, 0, -1, 1, 1, 0, 1};

// a renderer's GL objects, made whole or not at all (null: no GL, or the shader failed, which is logged)
std::unique_ptr<FxGl> MakeFxGl(const char* name, const char* vertex, const char* fragment, int32_t capacity, size_t stride,
	std::span<const float> vertices, int components = 2);
void KillFxGl(std::unique_ptr<FxGl>& gl);
// An empty name requests an analytic shader. A named asset needs a loaded 2D texture.
bool FxTextureReady(const char* pool, const std::string& texture);
// instances [lo, hi) of `data` into the buffer
void UploadFx(FxGl& gl, const void* data, int32_t lo, int32_t hi);
// `count` instances of the bound mesh with the bound state and the enabled program, with gl.texture on unit 0 when it has one
void DrawFx(FxGl& gl, int32_t count);

} // namespace KT1::FxDraw

#endif
