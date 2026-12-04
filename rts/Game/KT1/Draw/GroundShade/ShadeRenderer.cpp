/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 GroundShade: the GL half (ShadeRenderer.h).

#include "Game/KT1/Draw/GroundShade/ShadeRenderer.h"

#include <string>

#include "Game/Camera.h"
#include "Game/CameraHandler.h"
#include "Game/KT1/Host/DrawView.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Rendering/GL/SubState.h"
#include "Rendering/SupComFogMask.h"
#include "Rendering/Shaders/Shader.h"
#include "Rendering/Shaders/ShaderHandler.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/VFSModes.h"
#include "System/Log/ILog.h"

namespace KT1::GroundShade {

namespace {

constexpr const char* NAME = "GroundShade";
constexpr float OFFSET = -2.0f;           // DESIGN: the polygon offset's factor and units (gfx_ground_shade.lua)
constexpr int UNITS = 2;                  // DESIGN: texture units 0 (scorch) and 1 (glow)
constexpr int FOG_UNIT = 2;               // DESIGN: texture unit of the vision fog mask

bool ReadFile(const std::string& path, std::string& out) {
	CFileHandler file(path, SPRING_VFS_ZIP);
	return file.FileExists() && file.LoadStringData(out);
}

// the world matrices LuaUI's world call-ins start from (LuaOpenGL::ResetWorldMatrices), pushed
void PushWorldMatrices() {
	const CCamera* active = CCamera::GetActive();
	glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadMatrixf(active->GetProjectionMatrix());
	glMatrixMode(GL_MODELVIEW);  glPushMatrix(); glLoadMatrixf(active->GetViewMatrix());
}

void PopMatrices() {
	glMatrixMode(GL_PROJECTION); glPopMatrix();
	glMatrixMode(GL_MODELVIEW);  glPopMatrix();
}

// the discs' strips, one per band (gl.BeginEnd per band)
void EmitStrips(const std::vector<DiscVertex>& vertices, size_t stride) {
	for (size_t first = 0; stride > 0 && first + stride <= vertices.size(); first += stride) {
		glBegin(GL_TRIANGLE_STRIP);
		for (size_t i = first; i < first + stride; ++i) {
			glColor4fv(vertices[i].rgba);
			glVertex3f(vertices[i].x, vertices[i].z, 0.0f);
		}
		glEnd();
	}
}

size_t StripSize(const ShadeConfig& c) {
	return (c.disc_segments < 1) ? 0 : static_cast<size_t>(c.disc_segments + 1) * 2;   // DESIGN: an inner and an outer vertex
}

} // namespace

bool Renderer::BuildShader(const ShadeConfig& config) {
	if (shader != nullptr) return true;
	std::string vertex, fragment;
	if (!ReadFile(config.vertex_shader, vertex) || !ReadFile(config.fragment_shader, fragment)) {
		LOG_L(L_WARNING, "[GROUND-SHADE] shader sources missing");
		return false;
	}
	shader = shaderHandler->CreateProgramObject("[KT1]", NAME);
	shader->AttachShaderObject(shaderHandler->CreateShaderObject(vertex, "", GL_VERTEX_SHADER));
	shader->AttachShaderObject(shaderHandler->CreateShaderObject(fragment, "", GL_FRAGMENT_SHADER));
	shader->Link();
	if (!shader->IsValid()) {
		LOG_L(L_WARNING, "[GROUND-SHADE] shader failed: %s", shader->GetLog().c_str());
		shaderHandler->ReleaseProgramObject("[KT1]", NAME);
		shader = nullptr;
		return false;
	}
	shader->Enable();
	shader->SetUniform("scorchTex", 0);
	shader->SetUniform("glowTex", 1);
	shader->SetUniform("fogMaskTex", FOG_UNIT);
	shader->Disable();
	return true;
}

// one strip per row of cells, made once: later changes of the ground do not move it (as the widget's list)
void Renderer::BuildMesh(const ShadeConfig& config, const DrawView& view) {
	if (mesh != 0) glDeleteLists(mesh, 1);
	mapX = static_cast<float>(mapDims.mapx * SQUARE_SIZE);
	mapZ = static_cast<float>(mapDims.mapy * SQUARE_SIZE);
	mesh = 0;
	if (!(config.cell > 0.0f)) return;
	const int nx = static_cast<int>(mapX / config.cell), nz = static_cast<int>(mapZ / config.cell);
	mesh = glGenLists(1);
	if (mesh == 0) return;
	const auto vertex = [this, &config, &view](float x, float z) {
		const float3& normal = CGround::GetSmoothNormal(x, z, false);   // GetGroundNormal's default
		glNormal3f(normal.x, normal.y, normal.z);
		glTexCoord2f(x / mapX, z / mapZ);
		glVertex3f(x, view.GroundHeight(x, z) + config.lift, z);
	};
	glNewList(mesh, GL_COMPILE);
	for (int j = 0; j < nz; ++j) {
		const float z0 = static_cast<float>(j) * config.cell, z1 = static_cast<float>(j + 1) * config.cell;
		glBegin(GL_TRIANGLE_STRIP);
		for (int i = 0; i <= nx; ++i) {
			const float x = static_cast<float>(i) * config.cell;
			vertex(x, z0);
			vertex(x, z1);
		}
		glEnd();
	}
	glEndList();
}

// RGBA8, linear, clamped, with its own framebuffer, cleared (gl.CreateTexture with fbo)
bool Renderer::MakeTarget(Target& target, int size) {
	GLint texture = 0, fbo = 0;
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
	glGetIntegerv(GL_FRAMEBUFFER_BINDING_EXT, &fbo);
	target.size = size;
	glGenTextures(1, &target.texture);
	glBindTexture(GL_TEXTURE_2D, target.texture);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glBindTexture(GL_TEXTURE_2D, texture);
	glGenFramebuffersEXT(1, &target.fbo);
	glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, target.fbo);
	glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_2D, target.texture, 0);
	const bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER_EXT) == GL_FRAMEBUFFER_COMPLETE_EXT;
	if (complete) {
		glPushAttrib(GL_COLOR_BUFFER_BIT);
		glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
		glClear(GL_COLOR_BUFFER_BIT);
		glPopAttrib();
	}
	glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, fbo);
	if (!complete) KillTarget(target);
	return complete;
}

void Renderer::KillTarget(Target& target) {
	if (target.fbo != 0) glDeleteFramebuffersEXT(1, &target.fbo);
	if (target.texture != 0) glDeleteTextures(1, &target.texture);
	target = Target();
}

bool Renderer::BuildTextures(const ShadeConfig& config) {
	if (HasTextures()) return true;
	if (MakeTarget(scorch, config.scorch_texture) && MakeTarget(glow, config.glow_texture)) return true;
	KillTarget(scorch);
	KillTarget(glow);
	return false;
}

// gl.RenderToTexture with the widget's matrices: map elmos onto the whole texture
template<class Paint> void Renderer::Into(const Target& target, bool alone, Paint paint) const {
	GLint fbo = 0, mode = 0;
	glGetIntegerv(GL_FRAMEBUFFER_BINDING_EXT, &fbo);
	glGetIntegerv(GL_MATRIX_MODE, &mode);
	glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, target.fbo);
	glPushAttrib(GL_VIEWPORT_BIT | GL_COLOR_BUFFER_BIT | GL_CURRENT_BIT | GL_ENABLE_BIT);
	if (alone) {
		for (const GLenum off : {GL_ALPHA_TEST, GL_CULL_FACE, GL_DEPTH_TEST, GL_SCISSOR_TEST, GL_STENCIL_TEST, GL_TEXTURE_2D})
			glDisable(off);
		glUseProgram(0);
	}
	glViewport(0, 0, target.size, target.size);
	glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity();
	glMatrixMode(GL_MODELVIEW);  glPushMatrix(); glLoadIdentity();
	glTranslatef(-1.0f, -1.0f, 0.0f);
	glScalef(2.0f / mapX, 2.0f / mapZ, 1.0f);   // DESIGN: 0 .. map to -1 .. 1
	paint();
	PopMatrices();
	glPopAttrib();
	glMatrixMode(mode);
	glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, fbo);
}

void Renderer::PaintScorch(const ShadeConfig& config, const std::vector<Blob>& blobs, bool decay, bool alone,
	std::vector<DiscVertex>& scratch) {
	Into(scorch, alone, [&] {
		if (decay) {
			glBlendFunc(GL_ZERO, GL_SRC_COLOR);
			glEnable(GL_BLEND);
			glColor4f(config.scorch_decay, config.scorch_decay, config.scorch_decay, config.scorch_decay);
			glRectf(0.0f, 0.0f, mapX, mapZ);
		}
		if (blobs.empty()) return;
		glBlendFunc(GL_ONE, GL_ONE);
		glEnable(GL_BLEND);
		constexpr float WHITE[3] = {1.0f, 1.0f, 1.0f};   // DESIGN
		for (const Blob& b : blobs) {
			scratch.clear();
			DiscVertices(config, b.x, b.z, b.radius, b.strength, config.scorch_profile, WHITE, scratch);
			EmitStrips(scratch, StripSize(config));
		}
	});
}

void Renderer::PaintGlow(const ShadeConfig& config, const std::vector<GlowDisc>& glows, bool alone,
	std::vector<DiscVertex>& scratch) {
	Into(glow, alone, [&] {
		glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
		glClear(GL_COLOR_BUFFER_BIT);
		glBlendFunc(GL_ONE, GL_ONE);
		glEnable(GL_BLEND);
		for (const GlowDisc& g : glows) {
			scratch.clear();
			DiscVertices(config, g.x, g.z, g.radius, 1.0f, config.glow_profile, g.rgb, scratch);
			EmitStrips(scratch, StripSize(config));
		}
	});
}

void Renderer::Draw(const ShadeUniforms& u, bool alone) {
	if (!Ready()) return;
	GLint mode = 0;
	glGetIntegerv(GL_MATRIX_MODE, &mode);
	if (alone) {
		glPushAttrib(GL_ENABLE_BIT);
		glDisable(GL_ALPHA_TEST);
		PushWorldMatrices();
	}
	{
		using namespace GL::State;
		auto state = GL::SubState(DepthTest(GL_TRUE), DepthFunc(GL_LEQUAL), DepthMask(GL_FALSE), PolygonOffsetFill(GL_TRUE),
			PolygonOffsetLine(GL_TRUE), PolygonOffsetPoint(GL_TRUE), Culling(GL_FALSE), Blending(GL_TRUE),
			BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA));
		// the offset's values are not tracked by the state stack: read and put back
		float factor = 0.0f, offsetUnits = 0.0f;
		glGetFloatv(GL_POLYGON_OFFSET_FACTOR, &factor);
		glGetFloatv(GL_POLYGON_OFFSET_UNITS, &offsetUnits);
		glPolygonOffset(OFFSET, OFFSET);
		shader->Enable();
		shader->SetUniform("eye", u.eye[0], u.eye[1], u.eye[2]);
		shader->SetUniform("level", u.level);
		shader->SetUniform("waterLevel", u.waterLevel);
		shader->SetUniform("wetBand", u.wetBand);
		shader->SetUniform("wetTint", u.wetTint[0], u.wetTint[1], u.wetTint[2]);
		shader->SetUniform("detailAmp", u.detailAmp);
		shader->SetUniform("detailLight", u.detailLight[0], u.detailLight[1], u.detailLight[2]);
		shader->SetUniform("detailScale", u.detailScale);
		shader->SetUniform("detailFade", u.detailFade);
		shader->SetUniform("scorchAmp", u.scorchAmp);
		// UI-GAP-026 R2: the light this pass adds goes under the vision fog's multiply too (the ground's own colour has it from
		// the ground shader); fogMaskOn 0 keeps an older shader file or a frame without the mask as it was
		const bool fogMask = CCameraHandler::GetActiveCamera()->GetCamType() == CCamera::CAMTYPE_PLAYER && SupComFogMask::Bind(FOG_UNIT);
		SupComFogMask::SetUniforms(shader, fogMask);
		shader->SetUniform("fogMaskOn", fogMask ? 1.0f : 0.0f);
		const GLuint textures[UNITS] = {scorch.texture, glow.texture};
		GLint bound[UNITS] = {0, 0};
		for (int i = 0; i < UNITS; ++i) {
			glActiveTexture(GL_TEXTURE0 + i);
			glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound[i]);
			if (textures[i] != 0) glBindTexture(GL_TEXTURE_2D, textures[i]);
		}
		glActiveTexture(GL_TEXTURE0);
		glCallList(mesh);
		for (int i = 0; i < UNITS; ++i) {
			glActiveTexture(GL_TEXTURE0 + i);
			glBindTexture(GL_TEXTURE_2D, bound[i]);
		}
		glActiveTexture(GL_TEXTURE0);
		if (fogMask) SupComFogMask::Unbind(FOG_UNIT);
		shader->Disable();
		glPolygonOffset(factor, offsetUnits);
	}
	if (alone) {
		PopMatrices();
		glPopAttrib();
	}
	glMatrixMode(mode);
}

void Renderer::Kill() {
	if (shader != nullptr) shaderHandler->ReleaseProgramObject("[KT1]", NAME);
	shader = nullptr;
	if (mesh != 0) glDeleteLists(mesh, 1);
	mesh = 0;
	KillTarget(scorch);
	KillTarget(glow);
}

} // namespace KT1::GroundShade
