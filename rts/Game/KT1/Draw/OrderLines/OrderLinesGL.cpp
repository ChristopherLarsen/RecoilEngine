/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system OrderLines: OrderLinesGL.h.

#include "OrderLinesGL.h"

namespace KT1 {
namespace OrderLinesGL {
namespace {
void Set(GLenum cap, GLboolean on) { if (on) glEnable(cap); else glDisable(cap); }
}

// saves what Restore puts back, then sets the Lua's world state (ResetGLState; no depth test, no depth write)
void State::Save() {
	glGetFloatv(GL_LINE_WIDTH, &lineWidth);
	glGetBooleanv(GL_DEPTH_TEST, &depthTest);
	glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
	glGetBooleanv(GL_BLEND, &blend);
	glGetBooleanv(GL_CULL_FACE, &cull);
	glGetBooleanv(GL_TEXTURE_2D, &tex);
	glGetBooleanv(GL_ALPHA_TEST, &alphaTest);
	offFill = glIsEnabled(GL_POLYGON_OFFSET_FILL);
	offLine = glIsEnabled(GL_POLYGON_OFFSET_LINE);
	offPoint = glIsEnabled(GL_POLYGON_OFFSET_POINT);
	glGetIntegerv(GL_DEPTH_FUNC, &depthFunc);
	glGetIntegerv(GL_BLEND_SRC, &blendSrc);
	glGetIntegerv(GL_BLEND_DST, &blendDst);
	glGetFloatv(GL_POLYGON_OFFSET_FACTOR, &offFactor);
	glGetFloatv(GL_POLYGON_OFFSET_UNITS, &offUnits);
	glGetFloatv(GL_CURRENT_COLOR, colour);
	glGetIntegerv(GL_CURRENT_PROGRAM, &program);
	glGetBooleanv(GL_COLOR_WRITEMASK, colourMask);
	glGetIntegerv(GL_POLYGON_MODE, polygonMode);
	glGetBooleanv(GL_LIGHTING, &lighting);
	glGetIntegerv(GL_BLEND_EQUATION_RGB, &blendEq);
	glGetIntegerv(GL_BLEND_SRC_ALPHA, &blendSrcA);
	glGetIntegerv(GL_BLEND_DST_ALPHA, &blendDstA);
	glGetIntegerv(GL_SHADE_MODEL, &shadeModel);
	glUseProgram(0);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glDisable(GL_LIGHTING);
	glBlendEquation(GL_FUNC_ADD);
	glShadeModel(GL_SMOOTH);

	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glDisable(GL_ALPHA_TEST);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glDepthMask(GL_FALSE);
	glDisable(GL_CULL_FACE);
}



void State::Restore() {
	Set(GL_DEPTH_TEST, depthTest);
	glDepthMask(depthMask);
	Set(GL_BLEND, blend);
	Set(GL_CULL_FACE, cull);
	Set(GL_TEXTURE_2D, tex);
	Set(GL_ALPHA_TEST, alphaTest);
	Set(GL_POLYGON_OFFSET_FILL, offFill);
	Set(GL_POLYGON_OFFSET_LINE, offLine);
	Set(GL_POLYGON_OFFSET_POINT, offPoint);
	glDepthFunc(static_cast<GLenum>(depthFunc));
	glBlendFuncSeparate(static_cast<GLenum>(blendSrc), static_cast<GLenum>(blendDst), static_cast<GLenum>(blendSrcA),
	                    static_cast<GLenum>(blendDstA));
	glBlendEquation(static_cast<GLenum>(blendEq));
	glShadeModel(static_cast<GLenum>(shadeModel));
	Set(GL_LIGHTING, lighting);
	glPolygonMode(GL_FRONT, static_cast<GLenum>(polygonMode[0]));
	glPolygonMode(GL_BACK, static_cast<GLenum>(polygonMode[1]));
	glColorMask(colourMask[0], colourMask[1], colourMask[2], colourMask[3]);
	glUseProgram(static_cast<GLuint>(program));
	glPolygonOffset(offFactor, offUnits);
	glColor4fv(colour);
	glLineWidth(lineWidth);
}

} // namespace OrderLinesGL
} // namespace KT1
