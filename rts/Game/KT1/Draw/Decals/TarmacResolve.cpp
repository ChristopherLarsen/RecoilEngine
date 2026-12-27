/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Bug 3: same world tile, single coverage. Use the existing projected fragments, so the
// decision follows the actual terrain, lifetime, visibility and RND-006 zoom fade.
#include "TarmacResolve.h"

#include <algorithm>
#include <array>
#include <cstdint>

#include "Game/Camera.h"
#include "Map/Ground.h"
#include "Rendering/Env/Decals/GroundDecal.h"
#include "Rendering/Env/Decals/SupComDecalCut.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/Shaders/Shader.h"
#include "System/Log/ILog.h"

namespace KT1::FxDecals {
namespace {
struct Tile {
	float4 uv;
	float x0, z0, x1, z1;
	bool overlap = false;

	void Include(float x, float z, float r) {
		// The union box may schedule an unnecessary pass, but cannot miss a pair.
		overlap |= (x + r >= x0 && x - r <= x1 && z + r >= z0 && z - r <= z1);
		x0 = std::min(x0, x - r);
		z0 = std::min(z0, z - r);
		x1 = std::max(x1, x + r);
		z1 = std::max(z1, z + r);
	}
};

// At most one tile per faction. A conservative sphere is enough to skip distant plates.
// Slots follow the atlas, not faction letters or the mask's artistic parameters.
int FindTiles(const std::vector<GroundDecal>& decals, std::array<Tile, 4>& tiles)
{
	int count = 0;
	for (const GroundDecal& d: decals) {
		if (d.info.type != static_cast<unsigned int>(GroundDecal::Type::DECAL_PLATE) || d.userDefined[1].x <= 0.0f)
			continue;
		const auto& cut = d.userDefined[0];
		if (d.visMult <= 0.0f || (cut.z > 0.5f && cut.y > 0.0f && SupComDecalCut::zoom >= cut.y))
			continue;
		const float2 mid = (d.posTL + d.posBR) * 0.5f;
		const float radius = d.posTL.Distance(mid) + d.height;
		if (!camera->InView(float3(mid.x, CGround::GetHeightReal(mid.x, mid.y, false), mid.y), radius))
			continue;
		int i = 0;
		const auto& uv = d.texMainOffsets;
		while (i < count && (tiles[i].uv.x != uv.x || tiles[i].uv.y != uv.y || tiles[i].uv.z != uv.z || tiles[i].uv.w != uv.w))
			++i;
		if (i < count) {
			tiles[i].Include(mid.x, mid.y, radius);
		} else if (count < 4) {
			tiles[count++] = {uv, mid.x - radius, mid.y - radius, mid.x + radius, mid.y + radius};
		}
	}
	int active = 0;
	for (int i = 0; i < count; ++i)
		if (tiles[i].overlap) tiles[active++] = tiles[i];
	return active;
}
}

TarmacResolve::~TarmacResolve() { Release(); }

void TarmacResolve::Release()
{
	if (fbo != 0) glDeleteFramebuffers(1, &fbo);
	if (texture != 0) glDeleteTextures(1, &texture);
	fbo = texture = 0;
	width = height = samples = channels = 0;
}

// Called with scratch texture unit active and restores the draw framebuffer in Draw.
// Retain the high-water channel count to avoid reallocating while panning between bases.
bool TarmacResolve::Prepare(int w, int h, int ms, int n)
{
	const int required = (n == 3) ? 4 : n;
	if (width == w && height == h && samples == ms && channels >= required)
		return fbo != 0;
	Release();
	width = w;
	height = h;
	samples = ms;
	channels = required;
	const GLenum format = channels == 1 ? GL_R32F : channels == 2 ? GL_RG32F : GL_RGBA32F;
	const GLenum target = ms > 0 ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D;
	glGenTextures(1, &texture);
	glBindTexture(target, texture);
	if (ms > 0) {
		glTexImage2DMultisample(target, ms, format, w, h, GL_TRUE);
	} else {
		glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexImage2D(target, 0, format, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
	}
	glBindTexture(target, 0);
	glGenFramebuffers(1, &fbo);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
	glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, target, texture, 0);
	if (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE)
		return true;
	LOG_L(L_WARNING, "[KT1] Tarmac coverage unavailable at %dx%d, samples=%d, channels=%d", w, h, ms, channels);
	glDeleteFramebuffers(1, &fbo);
	glDeleteTextures(1, &texture);
	fbo = texture = 0;
	return false;
}

void TarmacResolve::Draw(Shader::IProgramObject& shader, const std::vector<GroundDecal>& decals, int ms)
{
	const auto draw = [&]() { glDrawArraysInstanced(GL_TRIANGLES, 0, 36, decals.size()); };
	std::array<Tile, 4> tiles{};
	const int count = FindTiles(decals, tiles);
	shader.SetUniform("tarmacPass", 0);
	// The low 17 bits of the rank identify an instance in this draw.
	if (count == 0 || decals.size() > (1u << 17)) {
		draw();
		return;
	}
	GLint viewport[4], previousFBO, previousUnit, previousTexture;
	glGetIntegerv(GL_VIEWPORT, viewport);
	// DESIGN: bound the trial scratch allocation at 256 MiB, including HQ MSAA.
	const std::uint64_t bytes = std::uint64_t(viewport[2]) * viewport[3] * std::max(1, ms) * (count > 2 ? 4 : count) * 4;
	if (bytes > (256ull << 20)) {
		if (!warned) LOG_L(L_WARNING, "[KT1] Tarmac coverage exceeds scratch budget at %dx%d, samples=%d", viewport[2], viewport[3], ms);
		warned = true;
		draw();
		return;
	}
	glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &previousFBO);
	glGetIntegerv(GL_ACTIVE_TEXTURE, &previousUnit);
	glActiveTexture(GL_TEXTURE10);
	const GLenum target = ms > 0 ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D;
	glGetIntegerv(ms > 0 ? GL_TEXTURE_BINDING_2D_MULTISAMPLE : GL_TEXTURE_BINDING_2D, &previousTexture);
	const bool ready = Prepare(viewport[2], viewport[3], ms, count);
	if (ready) {
		const char* keys[] = {"tarmacUV0", "tarmacUV1", "tarmacUV2", "tarmacUV3"};
		for (int i = 0; i < count; ++i) {
			const auto& uv = tiles[i].uv;
			shader.SetUniform(keys[i], uv.x, uv.y, uv.z, uv.w);
		}
		shader.SetUniform("tarmacCount", count);
		shader.SetUniform("tarmacOrigin", viewport[0], viewport[1]);
		shader.SetUniform("tarmacPass", 1);
		GLint rgb, alpha;
		GLboolean mask[4];
		glGetIntegeri_v(GL_BLEND_EQUATION_RGB, 0, &rgb);
		glGetIntegeri_v(GL_BLEND_EQUATION_ALPHA, 0, &alpha);
		glGetBooleani_v(GL_COLOR_WRITEMASK, 0, mask);
		const bool alphaTest = glIsEnabled(GL_ALPHA_TEST);
		const bool scissor = glIsEnabled(GL_SCISSOR_TEST);
		const bool coverage = glIsEnabled(GL_SAMPLE_ALPHA_TO_COVERAGE);
		glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
		glDisable(GL_SCISSOR_TEST);
		glDisable(GL_ALPHA_TEST);
		glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		glBlendEquationi(0, GL_MAX);
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
		glViewport(0, 0, width, height);
		const GLfloat zero[4] = {};
		glClearBufferfv(GL_COLOR, 0, zero);
		draw();
		glViewport(viewport[0], viewport[1], width, height);
		glBlendEquationSeparatei(0, rgb, alpha);
		glColorMaski(0, mask[0], mask[1], mask[2], mask[3]);
		if (alphaTest) glEnable(GL_ALPHA_TEST);
		if (coverage) glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
		if (scissor) glEnable(GL_SCISSOR_TEST);
		shader.SetUniform("tarmacPass", 2);
	}
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, previousFBO);
	if (ready) glBindTexture(target, texture);
	draw();
	glBindTexture(target, previousTexture);
	glActiveTexture(previousUnit);
}

}
