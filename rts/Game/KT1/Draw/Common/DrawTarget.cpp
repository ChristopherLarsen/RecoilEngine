/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw: DrawTarget.h.

#include "DrawTarget.h"

#include "Rendering/Shaders/Shader.h"
#include "Rendering/Shaders/ShaderHandler.h"
#include "System/Log/ILog.h"

namespace KT1 {

bool DrawTarget::Make(int w, int h, GLint format, bool linear) {
	Kill();
	GLint boundTexture = 0, boundFbo = 0;
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &boundTexture);
	glGetIntegerv(GL_FRAMEBUFFER_BINDING_EXT, &boundFbo);
	width = w;
	height = h;
	const bool oneChannel = format == GL_R16F;
	glGenTextures(1, &texture);
	glBindTexture(GL_TEXTURE_2D, texture);
	glTexImage2D(GL_TEXTURE_2D, 0, format, w, h, 0, oneChannel ? GL_RED : GL_RGBA, oneChannel ? GL_FLOAT : GL_UNSIGNED_BYTE, nullptr);
	const GLint filter = linear ? GL_LINEAR : GL_NEAREST;
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glBindTexture(GL_TEXTURE_2D, boundTexture);
	glGenFramebuffersEXT(1, &fbo);
	glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, fbo);
	glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_2D, texture, 0);
	const bool complete = glCheckFramebufferStatusEXT(GL_FRAMEBUFFER_EXT) == GL_FRAMEBUFFER_COMPLETE_EXT;
	if (complete) {
		glPushAttrib(GL_COLOR_BUFFER_BIT);
		glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
		glClear(GL_COLOR_BUFFER_BIT);
		glPopAttrib();
	}
	glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, boundFbo);
	if (!complete) Kill();
	return complete;
}

void DrawTarget::Kill() {
	if (fbo != 0) glDeleteFramebuffersEXT(1, &fbo);
	if (texture != 0) glDeleteTextures(1, &texture);
	fbo = texture = 0;
}

void DrawTarget::Begin() {
	glGetIntegerv(GL_FRAMEBUFFER_BINDING_EXT, &before);
	glGetIntegerv(GL_MATRIX_MODE, &mode);
	glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, fbo);
	glPushAttrib(GL_VIEWPORT_BIT | GL_COLOR_BUFFER_BIT | GL_CURRENT_BIT | GL_ENABLE_BIT | GL_DEPTH_BUFFER_BIT);
	for (const GLenum off: {GL_ALPHA_TEST, GL_CULL_FACE, GL_DEPTH_TEST, GL_SCISSOR_TEST, GL_STENCIL_TEST}) glDisable(off);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glViewport(0, 0, width, height);
	DrawGl::PushIdentity();
}

void DrawTarget::End() {
	DrawGl::PopIdentity();
	glPopAttrib();
	glMatrixMode(mode);
	glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, before);
}

namespace DrawGl {

Shader::IProgramObject* Program(const char* name, const std::string& vertex, const std::string& fragment) {
	auto* program = shaderHandler->CreateProgramObject("[KT1]", name);
	if (!vertex.empty()) program->AttachShaderObject(shaderHandler->CreateShaderObject(vertex, "", GL_VERTEX_SHADER));
	program->AttachShaderObject(shaderHandler->CreateShaderObject(fragment, "", GL_FRAGMENT_SHADER));
	program->Link();
	if (program->IsValid()) return program;
	LOG_L(L_WARNING, "[KT1] %s: shader: %s", name, program->GetLog().c_str());
	shaderHandler->ReleaseProgramObject("[KT1]", name);
	return nullptr;
}

void Release(const char* name, Shader::IProgramObject*& program) {
	if (program != nullptr) shaderHandler->ReleaseProgramObject("[KT1]", name);
	program = nullptr;
}

void TexRect(float x0, float y0, float x1, float y1, float s0, float t0, float s1, float t1) {
	glBegin(GL_QUADS);
	glTexCoord2f(s0, t0); glVertex2f(x0, y0);
	glTexCoord2f(s1, t0); glVertex2f(x1, y0);
	glTexCoord2f(s1, t1); glVertex2f(x1, y1);
	glTexCoord2f(s0, t1); glVertex2f(x0, y1);
	glEnd();
}

void Texture(int unit, GLuint texture) {
	glActiveTexture(GL_TEXTURE0 + unit);
	glBindTexture(GL_TEXTURE_2D, texture);
	glActiveTexture(GL_TEXTURE0);
}

void PushIdentity() {
	glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity();
	glMatrixMode(GL_MODELVIEW);  glPushMatrix(); glLoadIdentity();
}

void PopIdentity() {
	glMatrixMode(GL_PROJECTION); glPopMatrix();
	glMatrixMode(GL_MODELVIEW);  glPopMatrix();
}

} // namespace DrawGl
} // namespace KT1
