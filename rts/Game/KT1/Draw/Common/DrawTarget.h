/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw: a texture a draw system paints into (gl.CreateTexture with fbo, gl.RenderToTexture), and the small pieces the
// ported screen passes share. Draw side only.

#ifndef KT1_DRAW_TARGET_H
#define KT1_DRAW_TARGET_H

#include <string>

#include "Rendering/GL/myGL.h"

namespace Shader { struct IProgramObject; }

namespace KT1 {

class DrawTarget {
public:
	// clamped to the edge. false: no complete framebuffer (nothing kept)
	bool Make(int width, int height, GLint format, bool linear);
	void Kill();
	bool Valid() const { return fbo != 0; }
	GLuint Texture() const { return texture; }
	int Width() const { return width; }
	int Height() const { return height; }

	// between the two, drawing goes into the texture (its whole size as viewport, identity matrices); the framebuffer,
	// viewport and matrices come back at End
	void Begin();
	void End();

private:
	GLuint texture = 0, fbo = 0;
	int width = 0, height = 0;
	GLint before = 0, mode = 0;
};

namespace DrawGl {

// a program of two sources; null: failed and logged under `name`. An empty vertex source: the fixed vertex stage.
Shader::IProgramObject* Program(const char* name, const std::string& vertex, const std::string& fragment);
void Release(const char* name, Shader::IProgramObject*& program);
// textured rectangle in the current matrices (gl.TexRect): t0 at y0
void TexRect(float x0, float y0, float x1, float y1, float s0, float t0, float s1, float t1);
void Texture(int unit, GLuint texture);   // a 2D texture on the unit; unit 0 active after
void PushIdentity();                      // clip space: identity on both matrix stacks, pushed
void PopIdentity();

} // namespace DrawGl
} // namespace KT1

#endif
