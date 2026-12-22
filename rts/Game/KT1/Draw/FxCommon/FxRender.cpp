/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS draw: the GL renderers of the family's pools (FxRender.h; LUA-FREE D03). Here: what they share, the ribbons
// and the shot bodies (the GL half of LuaRules/cfx_ribbons_gl4.lua). The particle renderer is FxParticleRender.cpp, the
// beams FxBeamRender.cpp, the ground quads FxGroundRender.cpp.

#include "Game/KT1/Draw/FxCommon/FxRender.h"

#include <algorithm>
#include <cmath>

#include "Game/Camera.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/ShotFollower/ShotMesh.h"
#include "Game/KT1/Draw/Common/FrameFacts.h"
#include "Game/KT1/Draw/FxCommon/FxGl.h"
#include "Game/KT1/Draw/FxCommon/FxShapeShaders.h"
#include "Rendering/GL/SubState.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/Shaders/Shader.h"
#include "Rendering/Shaders/ShaderHandler.h"
#include "Rendering/Textures/NamedTextures.h"
#include "System/Log/ILog.h"

namespace KT1::FxDraw {
namespace {

constexpr int MIN_MESH_COMPONENTS = 2, MAX_MESH_COMPONENTS = 4;   // DESIGN: quad/strip coordinates and prim shape data
constexpr int VEC4_BYTES = 4 * sizeof(float);   // DESIGN: instance attributes use up to four floats

// a ribbon look's own strip and its repeat, for a config that gives none (R.Ribbons of the Lua)
constexpr const char* RIBBON_TEXTURE[] = {"bitmaps/sp_fx/sp_ribbon_hot.tga", "bitmaps/sp_fx/sp_ribbon_smoke.tga"};
constexpr float RIBBON_TILE[] = {64.0f, 48.0f};   // DESIGN: elmos of ribbon per texture repeat: hot, smoke
constexpr const char* BODY_TEXTURE[] = {"bitmaps/sp_fx/sp_capsule.tga", "bitmaps/sp_fx/sp_plasma.tga",
	"bitmaps/sp_fx/sp_bomb.tga"};                  // by BodyLook

void SetupVertexArray(FxGl& gl, std::span<const float> vertices, int components) {
	gl.corners.Bind(GL_ARRAY_BUFFER);
	gl.corners.New(vertices.size_bytes(), GL_STATIC_DRAW, vertices.data());
	gl.corners.Unbind();
	gl.instances.Bind(GL_ARRAY_BUFFER);
	gl.instances.New(gl.stride * gl.capacity, GL_DYNAMIC_DRAW, nullptr);
	gl.instances.Unbind();
	gl.vao.Bind();
	gl.corners.Bind(GL_ARRAY_BUFFER);
	glEnableVertexAttribArray(0);
	glVertexAttribDivisor(0, 0);
	glVertexAttribPointer(0, components, GL_FLOAT, GL_FALSE, components * sizeof(float), nullptr);
	gl.instances.Bind(GL_ARRAY_BUFFER);
	const int vectors = static_cast<int>(gl.stride) / VEC4_BYTES;
	for (int i = 0; i < vectors; i++) {
		glEnableVertexAttribArray(1 + i);
		glVertexAttribDivisor(1 + i, 1);
		glVertexAttribPointer(1 + i, 4, GL_FLOAT, GL_FALSE, static_cast<GLsizei>(gl.stride),   // DESIGN: four floats a vector
			reinterpret_cast<const void*>(static_cast<size_t>(i) * VEC4_BYTES));
	}
	const int trailing = static_cast<int>(gl.stride % VEC4_BYTES / sizeof(float));
	if (trailing != 0) {
		const GLuint location = 1 + vectors;
		glEnableVertexAttribArray(location);
		glVertexAttribDivisor(location, 1);
		glVertexAttribPointer(location, trailing, GL_FLOAT, GL_FALSE, static_cast<GLsizei>(gl.stride),
			reinterpret_cast<const void*>(static_cast<size_t>(vectors) * VEC4_BYTES));
	}
	gl.vao.Unbind();
	gl.instances.Unbind();
	gl.corners.Unbind();
}

// elmos per screen pixel at one elmo from the eye
float PixelWorld(const CameraFacts& cam) {
	const CCamera* active = CCamera::GetActive();
	return 2.0f * std::tan(active->GetHalfFov()) / static_cast<float>(std::max(cam.viewH, 1));   // DESIGN: twice the half height
}

} // namespace

std::unique_ptr<FxGl> MakeFxGl(const char* name, const char* vertex, const char* fragment, int32_t capacity, size_t stride,
	std::span<const float> vertices, int components) {
	if (capacity <= 0 || shaderHandler == nullptr || components < MIN_MESH_COMPONENTS || components > MAX_MESH_COMPONENTS
		|| vertices.empty() || vertices.size() % components != 0)
		return nullptr;
	auto gl = std::make_unique<FxGl>();
	gl->name = name;
	gl->vertices = static_cast<int32_t>(vertices.size() / components);
	gl->capacity = capacity;
	gl->stride = stride;
	gl->shader = shaderHandler->CreateProgramObject("[KT1]", gl->name);
	gl->shader->AttachShaderObject(shaderHandler->CreateShaderObject(vertex, "", GL_VERTEX_SHADER));
	gl->shader->AttachShaderObject(shaderHandler->CreateShaderObject(fragment, "", GL_FRAGMENT_SHADER));
	gl->shader->Link();
	if (!gl->shader->IsValid()) {
		LOG_L(L_WARNING, "[KT1] effect pool %s: shader: %s", name, gl->shader->GetLog().c_str());
		KillFxGl(gl);
		return nullptr;
	}
	SetupVertexArray(*gl, vertices, components);
	return gl;
}

void KillFxGl(std::unique_ptr<FxGl>& gl) {
	if (gl == nullptr) return;
	if (gl->shader != nullptr) shaderHandler->ReleaseProgramObject("[KT1]", gl->name);
	gl.reset();
}

bool FxTextureReady(const char* pool, const std::string& texture) {
	if (texture.empty()) return true;
	// An explicit config rebind can retry an asset that the named texture cache saw missing.
	if (const auto* cached = CNamedTextures::GetInfo(texture); cached != nullptr && cached->id == 0)
		CNamedTextures::Free(texture);
	const CNamedTextures::TexInfo* info = CNamedTextures::GetInfo(texture, true);
	if (info != nullptr && info->id != 0 && info->texType == GL_TEXTURE_2D && info->xsize > 0 && info->ysize > 0)
		return true;
	LOG_L(L_WARNING, "[KT1] effect pool %s: cannot load 2D texture %s", pool, texture.c_str());
	return false;
}

void UploadFx(FxGl& gl, const void* data, int32_t lo, int32_t hi) {
	hi = std::min(hi, gl.capacity);
	if (hi <= lo || lo < 0) return;
	gl.instances.Bind(GL_ARRAY_BUFFER);
	gl.instances.SetBufferSubData(gl.stride * lo, gl.stride * (hi - lo), static_cast<const uint8_t*>(data) + gl.stride * lo);
	gl.instances.Unbind();
}

void DrawFx(FxGl& gl, int32_t count) {
	if (!gl.texture.empty()) {
		glActiveTexture(GL_TEXTURE0);
		CNamedTextures::Bind(gl.texture);
	}
	gl.vao.Bind();
	glDrawArraysInstanced(GL_TRIANGLES, 0, gl.vertices, std::min(count, gl.capacity));
	gl.vao.Unbind();
	if (!gl.texture.empty()) glBindTexture(GL_TEXTURE_2D, 0);
}

// ---------------------------------------------------------------- ribbons

RibbonRenderer::RibbonRenderer() = default;
RibbonRenderer::~RibbonRenderer() = default;

bool RibbonRenderer::Init(const char* name, const RibbonPoolConfig& config, bool requireTexture) {
	Kill();
	const int look = config.look == "smoke" ? static_cast<int>(RibbonLook::Smoke) : static_cast<int>(RibbonLook::Hot);
	const bool smoke = look == static_cast<int>(RibbonLook::Smoke);
	const std::string& texture = config.texture.empty() ? RIBBON_TEXTURE[look] : config.texture;
	if (requireTexture && !FxTextureReady(name, texture)) return false;
	gl = MakeFxGl(name, RIBBON_VS, smoke ? RIBBON_SMOKE_FS : RIBBON_HOT_FS, config.max, sizeof(RibbonSegment), FX_STRIP);
	if (gl == nullptr) return false;
	gl->texture = texture;
	gl->additive = !smoke;
	return true;
}

void RibbonRenderer::Draw(RibbonPool& pool, const FrameFacts& facts, float now, float simNow) {
	if (gl == nullptr || !Core::Rate::IsSet() || static_cast<int32_t>(pool.slots.size()) != gl->capacity) return;
	const bool all = gl->fresh;
	UploadFx(*gl, pool.slots.data(), all ? 0 : pool.dirtyLo, all ? pool.used : pool.dirtyHi);
	gl->fresh = false;
	pool.dirtyLo = pool.dirtyHi = 0;
	if (pool.used == 0 || now > pool.lastEnd) return;
	const RibbonPoolConfig& c = pool.config;
	const CameraFacts& cam = facts.Camera();
	using namespace GL::State;
	auto state = GL::SubState(Blending(GL_TRUE), BlendFunc(gl->additive ? GL_ONE : GL_SRC_ALPHA,
		gl->additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA), DepthTest(GL_TRUE), DepthFunc(GL_LEQUAL), DepthMask(GL_FALSE),
		Culling(GL_FALSE));
	Shader::IProgramObject& sh = *gl->shader;
	sh.Enable();
	sh.SetUniform("tex", 0);
	sh.SetUniformMatrix4x4("viewProj", false, &cam.viewProj.m[0]);
	sh.SetUniform("camPos", cam.pos.x, cam.pos.y, cam.pos.z);
	sh.SetUniform("now", now);
	sh.SetUniform("simT", simNow);
	sh.SetUniform("simFps", static_cast<float>(Core::Rate::StepsPerSecond()));
	sh.SetUniform("tile", c.tile > 0.0f ? c.tile : RIBBON_TILE[gl->additive ? 0 : 1]);
	sh.SetUniform("pxWorld", PixelWorld(cam));
	sh.SetUniform("refPixel", PixelWorld(cam) * static_cast<float>(std::max(cam.viewH, 1)) / Core::ShotFollower::REFERENCE_VIEW_HEIGHT);
	sh.SetUniform("minPx", std::max(c.min_px, 1.0f));
	sh.SetUniform("cap", c.cap);
	sh.SetUniform("head", c.head ? 1.0f : 0.0f);
	if (gl->additive) {
		sh.SetUniform("strip", c.strip);
		sh.SetUniform("fade", std::max(c.fade, 0.0f));
	}
	DrawFx(*gl, pool.used);
	sh.Disable();
}

void RibbonRenderer::Kill() { KillFxGl(gl); }

// ---------------------------------------------------------------- shot bodies

BodyRenderer::BodyRenderer() = default;
BodyRenderer::~BodyRenderer() = default;

bool BodyRenderer::Init(const char* name, BodyLook look, const std::string& texture, int32_t max, bool requireTexture) {
	Kill();
	const bool glow = look == BodyLook::Glow;
	const std::string& asset = texture.empty() ? BODY_TEXTURE[static_cast<int>(look)] : texture;
	if (requireTexture && !FxTextureReady(name, asset)) return false;
	gl = MakeFxGl(name, BODY_VS, glow ? BODY_GLOW_FS : BODY_CAPSULE_FS, max, sizeof(BodyInstance), FX_QUAD);
	if (gl == nullptr) return false;
	gl->texture = asset;
	gl->additive = glow;
	gl->facing = glow;
	return true;
}

void BodyRenderer::Draw(const InstanceList<BodyInstance>& list, const FrameFacts& facts, float now, float pulseHz,
	float since) {
	const int32_t count = static_cast<int32_t>(list.items.size());
	if (gl == nullptr || !Core::Rate::IsSet() || count == 0) return;
	UploadFx(*gl, list.items.data(), 0, count);     // the list says nothing of what changed: all of it
	const CameraFacts& cam = facts.Camera();
	using namespace GL::State;
	auto state = GL::SubState(Blending(GL_TRUE), BlendFunc(gl->additive ? GL_ONE : GL_SRC_ALPHA,
		gl->additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA), DepthTest(GL_TRUE), DepthFunc(GL_LEQUAL), DepthMask(GL_FALSE),
		Culling(GL_FALSE));
	Shader::IProgramObject& sh = *gl->shader;
	sh.Enable();
	sh.SetUniform("tex", 0);
	sh.SetUniformMatrix4x4("viewProj", false, &cam.viewProj.m[0]);
	sh.SetUniform("camPos", cam.pos.x, cam.pos.y, cam.pos.z);
	sh.SetUniform("camRight", cam.right.x, cam.right.y, cam.right.z);
	sh.SetUniform("camUp", cam.up.x, cam.up.y, cam.up.z);
	sh.SetUniform("now", now);
	sh.SetUniform("pulseHz", pulseHz);
	sh.SetUniform("since", std::max(since, 0.0f));
	sh.SetUniform("simFps", static_cast<float>(Core::Rate::StepsPerSecond()));
	sh.SetUniform("facing", static_cast<int>(gl->facing));
	DrawFx(*gl, count);
	sh.Disable();
}

void BodyRenderer::Kill() { KillFxGl(gl); }

} // namespace KT1::FxDraw
