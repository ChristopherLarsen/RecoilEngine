/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS draw: the GL half of a particle pool (FxRender.h; LUA-FREE D03; replaces pool:New, Draw and Delete of
// LuaRules/cfx_particles_gl4.lua). One instanced draw per pool; only the slots written since the last draw are uploaded
// (a pool that wrapped, or a renderer's first draw: all of them). The shared GL half is in FxRender.cpp.

#include "Game/KT1/Draw/FxCommon/FxRender.h"

#include "Game/KT1/Draw/Common/FrameFacts.h"
#include "Game/KT1/Draw/FxCommon/FxGl.h"
#include "Game/KT1/Draw/FxCommon/FxParticleShaders.h"
#include "Rendering/GL/SubState.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/Shaders/Shader.h"

namespace KT1::FxDraw {
namespace {

constexpr int GRADE_KEYS = 3;      // DESIGN: a pool's grade is edge, middle and hot

const char* LookShader(ParticleLook look) {
	switch (look) {
		case ParticleLook::Spark: return PARTICLE_SPARK_FS;
		case ParticleLook::Glow: return PARTICLE_GLOW_FS;
		case ParticleLook::Bubble: return PARTICLE_BUBBLE_FS;
		case ParticleLook::Arcs: return PARTICLE_ARCS_FS;
		case ParticleLook::Smoke: break;
	}
	return PARTICLE_SMOKE_FS;
}

// the uniforms a textured pool adds
void TextureUniforms(Shader::IProgramObject& sh, const ParticlePoolConfig& c, ParticleLook look) {
	const bool atlas = c.grid_cols > 0 && c.grid_rows > 0;
	const int columns = atlas ? c.grid_cols : c.frames;
	const int rows = atlas ? c.grid_rows : 1;
	sh.SetUniform("frames", static_cast<float>(atlas ? columns * rows : c.frames));
	sh.SetUniform("grid", static_cast<float>(columns), static_cast<float>(rows));
	sh.SetUniform("premul", static_cast<int>(c.premul));
	sh.SetUniform("energy", c.energy);
	sh.SetUniform("additive", static_cast<int>(look == ParticleLook::Spark || look == ParticleLook::Glow));
	sh.SetUniform("tex", 0);
	const bool ramp = c.ramp.size() == static_cast<size_t>(RAMP_KEYS);
	sh.SetUniform("useRamp", static_cast<int>(ramp));
	sh.SetUniform("rampOnly", static_cast<int>(c.ramp_only));
	if (ramp) {
		static const char* const names[RAMP_KEYS] = {"ramp0", "ramp1", "ramp2", "ramp3", "ramp4"};
		for (int i = 0; i < RAMP_KEYS; i++) {
			const float* k = c.ramp[i].rgba;
			sh.SetUniform(names[i], k[0], k[1], k[2], k[3]);   // DESIGN: red, green, blue, alpha
		}
	}
	sh.SetUniform("soft", c.soft);
	sh.SetUniform("spin", c.spin);
	const bool grade = c.grade.size() == static_cast<size_t>(GRADE_KEYS);
	sh.SetUniform("grade", static_cast<int>(grade));
	if (grade) {
		static const char* const names[GRADE_KEYS] = {"gradeEdge", "gradeMid", "gradeHot"};
		for (int i = 0; i < GRADE_KEYS; i++) {
			const float* k = c.grade[i].rgb;
			sh.SetUniform(names[i], k[0], k[1], k[2]);   // DESIGN: red, green, blue
		}
	}
}

void SetUniforms(Shader::IProgramObject& sh, const FxGl& gl, const ParticlePoolConfig& c, const FrameFacts& facts, float now) {
	const CameraFacts& cam = facts.Camera();
	const ParticleLook look = LookOf(c.look);
	// flat squares lie on the ground (x and z axes) instead of facing the camera
	const float3 right = c.flat ? float3(1.0f, 0.0f, 0.0f) : cam.right;
	const float3 up = c.flat ? float3(0.0f, 0.0f, 1.0f) : cam.up;
	sh.SetUniformMatrix4x4("viewProj", false, &cam.viewProj.m[0]);
	sh.SetUniform("camRight", right.x, right.y, right.z);
	sh.SetUniform("camUp", up.x, up.y, up.z);
	sh.SetUniform("now", now);
	sh.SetUniform("camPos", cam.pos.x, cam.pos.y, cam.pos.z);
	sh.SetUniform("pull", c.pull);
	sh.SetUniform("lift", c.lift);
	sh.SetUniform("stretch", static_cast<int>(look == ParticleLook::Spark));
	sh.SetUniform("elong", c.elong);
	sh.SetUniform("grow", c.grow);
	sh.SetUniform("heading", static_cast<int>(c.flat && c.heading));
	sh.SetUniform("variants", static_cast<int>(c.variants));
	if (!gl.texture.empty()) TextureUniforms(sh, c, look);
}

} // namespace

ParticleRenderer::ParticleRenderer() = default;
ParticleRenderer::~ParticleRenderer() = default;

bool ParticleRenderer::Init(const char* name, const ParticlePoolConfig& config, bool requireTexture) {
	Kill();
	if (requireTexture && !FxTextureReady(name, config.texture)) return false;
	const char* fragment = config.texture.empty() ? LookShader(LookOf(config.look)) : PARTICLE_SPRITE_FS;
	gl = MakeFxGl(name, PARTICLE_VS, fragment, config.max, sizeof(ParticleInstance), FX_QUAD);
	if (gl == nullptr) return false;
	gl->texture = config.texture;
	const ParticleLook look = LookOf(config.look);
	gl->additive = look == ParticleLook::Spark || look == ParticleLook::Glow || look == ParticleLook::Arcs;
	return true;
}

void ParticleRenderer::Draw(ParticlePool& pool, const FrameFacts& facts, float now) {
	if (gl == nullptr || static_cast<int32_t>(pool.slots.size()) != gl->capacity) return;
	const bool all = gl->fresh;
	UploadFx(*gl, pool.slots.data(), all ? 0 : pool.dirtyLo, all ? pool.used : pool.dirtyHi);
	gl->fresh = false;
	pool.dirtyLo = pool.dirtyHi = 0;
	if (pool.used == 0 || now > pool.lastEnd) return;
	GLenum source = gl->additive ? GL_ONE : GL_SRC_ALPHA;
	GLenum target = gl->additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA;
	if (!gl->texture.empty() && pool.config.premul) {
		source = GL_ONE;
		target = GL_ONE_MINUS_SRC_ALPHA;
	}
	using namespace GL::State;
	auto state = GL::SubState(Blending(GL_TRUE), BlendFunc(source, target), DepthTest(pool.config.depth ? GL_TRUE : GL_FALSE),
		DepthFunc(GL_LEQUAL), DepthMask(GL_FALSE), Culling(GL_FALSE));
	gl->shader->Enable();
	SetUniforms(*gl->shader, *gl, pool.config, facts, now);
	DrawFx(*gl, pool.used);
	gl->shader->Disable();
}

void ParticleRenderer::Kill() { KillFxGl(gl); }

} // namespace KT1::FxDraw
