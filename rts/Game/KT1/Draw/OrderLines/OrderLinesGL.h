/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system OrderLines: the GL state a Lua world draw starts from (LuaOpenGL::ResetGLState's parts the decals,
// lines and marks read), saved first and put back after.

#ifndef KT1_DRAW_ORDERLINES_GL_H
#define KT1_DRAW_ORDERLINES_GL_H

#include "Rendering/GL/myGL.h"

namespace KT1 {
namespace OrderLinesGL {

struct State {
	void Save();      // saves what Restore puts back, then sets the Lua's world state (no depth test, no depth write, blend)
	void Restore();
	GLboolean depthTest = GL_FALSE, depthMask = GL_TRUE, blend = GL_FALSE, cull = GL_FALSE, tex = GL_FALSE, alphaTest = GL_FALSE;
	GLboolean offFill = GL_FALSE, offLine = GL_FALSE, offPoint = GL_FALSE;
	GLint depthFunc = GL_LEQUAL, blendSrc = GL_SRC_ALPHA, blendDst = GL_ONE_MINUS_SRC_ALPHA;
	float offFactor = 0.0f, offUnits = 0.0f;
	float colour[4] = {1.0f, 1.0f, 1.0f, 1.0f};
	float lineWidth = 1.0f;
	GLint program = 0, polygonMode[2] = {GL_FILL, GL_FILL}, blendEq = GL_FUNC_ADD, blendSrcA = GL_ONE, blendDstA = GL_ZERO;
	GLint shadeModel = GL_SMOOTH;
	GLboolean colourMask[4] = {GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE}, lighting = GL_FALSE;
};

} // namespace OrderLinesGL
} // namespace KT1

#endif
