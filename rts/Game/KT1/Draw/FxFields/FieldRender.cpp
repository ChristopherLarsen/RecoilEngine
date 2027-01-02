/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxFields: the sphere draws (FieldRender.h; the GL half of LuaUI/fx/gl4_mesh.lua).

#include "Game/KT1/Draw/FxFields/FieldRender.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "Game/KT1/Draw/Common/FrameFacts.h"
#include "Game/KT1/Draw/FxCommon/FxGl.h"
#include "Game/KT1/Draw/FxFields/FieldShaders.h"
#include "Rendering/GL/SceneTarget.h"
#include "Rendering/GL/SubState.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/Shaders/Shader.h"
#include "System/SpringMath.h"

namespace KT1::FxFields {
namespace {

using namespace GL::State;
using KT1::FxDraw::FxGl;

constexpr int COMPONENTS = 3;   // DESIGN: x, y, z of a vertex, its own normal

// a unit sphere as plain triangles
std::vector<float> Sphere(int rings, int sectors) {
	std::vector<float> v;
	const auto point = [&](int i, int j) {
		const float lat = -math::HALFPI + math::PI * static_cast<float>(i) / static_cast<float>(rings);
		const float lon = math::TWOPI * static_cast<float>(j) / static_cast<float>(sectors);
		const float c = std::cos(lat);
		for (const float f: {c * std::cos(lon), std::sin(lat), c * std::sin(lon)}) v.push_back(f);
	};
	for (int i = 0; i < rings; ++i) {
		for (int j = 0; j < sectors; ++j) {
			point(i, j);
			point(i + 1, j);
			point(i + 1, j + 1);
			point(i, j);
			point(i + 1, j + 1);
			point(i, j + 1);
		}
	}
	return v;
}

void Common(Shader::IProgramObject& sh, const CameraFacts& cam, float now) {
	sh.SetUniformMatrix4x4("viewProj", false, &cam.viewProj.m[0]);
	sh.SetUniform("camPos", cam.pos.x, cam.pos.y, cam.pos.z);
	sh.SetUniform("now", now);
}

} // namespace

ShieldRenderer::ShieldRenderer() = default;
ShieldRenderer::~ShieldRenderer() = default;

bool ShieldRenderer::Init(const ShieldConfig& c) {
	Kill();
	for (const ShieldStyle* st : {&c.human, &c.arachnid, &c.grey, &c.hadean}) {
		if (st->look < 0 || st->look >= static_cast<int>(std::size(hitFull))) continue;
		if (st->hit_gone_s > 0.0f) hitFull[st->look] = std::clamp(st->hit_full_s / st->hit_gone_s, 0.0f, 0.99f);   // DESIGN: never no fade
		hitReach[st->look] = std::max(st->hit_reach, 0.01f);   // DESIGN: never none, the shader divides by it
	}
	gl = KT1::FxDraw::MakeFxGl("FxFields.shields", SHIELD_VS, SHIELD_FS, c.max, sizeof(ShieldInstance), Sphere(c.rings, c.sectors), COMPONENTS);
	if (gl == nullptr) return false;
	const HitTexel none;
	glGenBuffers(1, &hitBuffer);
	glBindBuffer(GL_TEXTURE_BUFFER, hitBuffer);
	glBufferData(GL_TEXTURE_BUFFER, sizeof(none), &none, GL_STREAM_DRAW);
	glBindBuffer(GL_TEXTURE_BUFFER, 0);
	glGenTextures(1, &hitTexture);
	glBindTexture(GL_TEXTURE_BUFFER, hitTexture);
	glTexBuffer(GL_TEXTURE_BUFFER, GL_RG32F, hitBuffer);
	glBindTexture(GL_TEXTURE_BUFFER, 0);
	return true;
}

void ShieldRenderer::Draw(const KT1::FxDraw::InstanceList<ShieldInstance>& list, const std::vector<HitTexel>& hits, const FrameFacts& facts, float now) {
	const int32_t n = static_cast<int32_t>(list.items.size());
	if (gl == nullptr || n == 0) return;
	KT1::FxDraw::UploadFx(*gl, list.items.data(), 0, n);
	if (!hits.empty()) {
		glBindBuffer(GL_TEXTURE_BUFFER, hitBuffer);
		glBufferData(GL_TEXTURE_BUFFER, static_cast<GLsizeiptr>(hits.size() * sizeof(HitTexel)), hits.data(), GL_STREAM_DRAW);
		glBindBuffer(GL_TEXTURE_BUFFER, 0);
	}
	auto state = GL::SubState(Blending(GL_TRUE), BlendFunc(GL_SRC_ALPHA, GL_ONE), DepthTest(GL_TRUE), DepthFunc(GL_LEQUAL),
		DepthMask(GL_FALSE), Culling(GL_TRUE), CullFace(GL_BACK));   // the outer wall only
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_BUFFER, hitTexture);
	gl->shader->Enable();
	Common(*gl->shader, facts.Camera(), now);
	gl->shader->SetUniform("hitFull", hitFull[0], hitFull[1], hitFull[2], hitFull[3]);
	gl->shader->SetUniform("hitReach", hitReach[0], hitReach[1], hitReach[2], hitReach[3]);
	gl->shader->SetUniform("hitList", 0);
	KT1::FxDraw::DrawFx(*gl, n);
	gl->shader->Disable();
	glBindTexture(GL_TEXTURE_BUFFER, 0);
}

void ShieldRenderer::Kill() {
	KT1::FxDraw::KillFxGl(gl);
	if (hitTexture != 0) glDeleteTextures(1, &hitTexture);
	if (hitBuffer != 0) glDeleteBuffers(1, &hitBuffer);
	hitTexture = hitBuffer = 0;
}

CloakRenderer::CloakRenderer() = default;
CloakRenderer::~CloakRenderer() = default;

bool CloakRenderer::Init(const CloakConfig& c) {
	Kill();
	gl = KT1::FxDraw::MakeFxGl("FxFields.cloaks", CLOAK_VS, CLOAK_FS, c.max, sizeof(CloakInstance), Sphere(c.rings, c.sectors), COMPONENTS);
	return gl != nullptr;
}

void CloakRenderer::CopyScreen(const std::vector<ScreenPart>& parts) {
	const auto view = sceneTarget.DrawRect();
	const int w = view[2], h = view[3];
	glActiveTexture(GL_TEXTURE0);
	if (screen == 0) glGenTextures(1, &screen);
	glBindTexture(GL_TEXTURE_2D, screen);
	if (w != screenW || h != screenH) {
		screenW = w;
		screenH = h;
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	}
	ScopedSceneReadResolve sceneRead(GL_COLOR_BUFFER_BIT);
	const auto copy = [&view](const ScreenPart& p) {
		glCopyTexSubImage2D(GL_TEXTURE_2D, 0, p.x, p.y, view[0] + p.x, view[1] + p.y, p.w, p.h);
	};
	if (parts.empty()) copy({0, 0, w, h});
	for (const ScreenPart& p: parts) copy(p);
}

void CloakRenderer::Draw(const KT1::FxDraw::InstanceList<CloakInstance>& list, const FrameFacts& facts, float now, bool refract,
		const std::vector<ScreenPart>& parts) {
	const int32_t n = static_cast<int32_t>(list.items.size());
	if (gl == nullptr || n == 0) return;
	if (refract) CopyScreen(parts);
	KT1::FxDraw::UploadFx(*gl, list.items.data(), 0, n);
	auto state = GL::SubState(Blending(GL_TRUE), BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA), DepthTest(GL_TRUE),
		DepthFunc(GL_LEQUAL), DepthMask(GL_FALSE), Culling(GL_FALSE));
	Shader::IProgramObject& sh = *gl->shader;
	sh.Enable();
	Common(sh, facts.Camera(), now);
	sh.SetUniform("screenTex", 0);
	const auto view = sceneTarget.DrawRect();
	sh.SetUniform("view", static_cast<float>(view[0]), static_cast<float>(view[1]), static_cast<float>(view[2]), static_cast<float>(view[3]));
	sh.SetUniform("refract", refract ? 1.0f : 0.0f);
	KT1::FxDraw::DrawFx(*gl, n);
	sh.Disable();
	if (refract) glBindTexture(GL_TEXTURE_2D, 0);
}

void CloakRenderer::Kill() {
	KT1::FxDraw::KillFxGl(gl);
	if (screen != 0) glDeleteTextures(1, &screen);
	screen = 0;
	screenW = screenH = 0;
}

} // namespace KT1::FxFields
