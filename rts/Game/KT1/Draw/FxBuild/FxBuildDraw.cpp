/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild: the world drawing (LUA-FREE D15), in the order the Lua gadgets drew by layer: the fog puffs (0), the
// criteria effects (11: dying models, smoke, sparks, flashes, cores), the build beams and ghosts (210) and the reclaim
// stream (211).

#include "Game/KT1/Draw/FxBuild/FxBuildSystem.h"

#include <algorithm>

#include "Game/Camera.h"
#include "Game/KT1/Draw/FxBuild/FxBuildGl.h"
#include "Game/KT1/Draw/FxBuild/SiteGhostDraw.h"
#include "Game/KT1/Draw/UnitMaterial/UnitArtShade.h"
#include "Game/KT1/Host/DrawShape.h"
#include "Game/KT1/Host/DrawSight.h"
#include "Rendering/GL/RenderBuffers.h"
#include "Rendering/GL/SubState.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/Shaders/Shader.h"
#include "System/Color.h"

namespace KT1::FxBuild {
namespace {

// the order of gfx_criteria_fx.lua DrawWorld: the flash over the smoke
constexpr CriteriaPool POOL_ORDER[] = {CriteriaPool::Smoke, CriteriaPool::Spark, CriteriaPool::Flash, CriteriaPool::Core};
constexpr float HEADING_DEGREES = 180.0f / 32768.0f;   // DESIGN: degrees per unit of engine heading
constexpr float BURN_MIN_S = 0.05f;       // DESIGN: the dying model's burn takes at least this

// the dying model, where the unit's own hull has gone: the engine's full draw, then a multiply pass that burns it toward the wreck's tint as the main blast nears
void DrawGhost(const Dying& g, const CriteriaConfig& c, float now) {
	glPushMatrix();
	glTranslatef(g.pos.x, g.pos.y, g.pos.z);
	glRotatef(static_cast<float>(g.heading) * HEADING_DEGREES, 0.0f, 1.0f, 0.0f);
	if (DrawShape::UnitDef(g.defId, g.team, false, true)) {
		const float k = std::min(1.0f, (now - g.from) / std::max(BURN_MIN_S, g.until - g.from));
		const float m = c.ghost_tint;     // the raw shape draws overbright: it starts dimmed
		using namespace GL::State;
		auto burn = GL::SubState(Blending(GL_TRUE), BlendFunc(GL_ZERO, GL_SRC_COLOR), PolygonOffsetFill(GL_TRUE));
		glPolygonOffset(-1.0f, -1.0f);   // DESIGN: the second pass lies just in front of the first
		glColor4f(m + (c.burnt_colour[0] - m) * k, m + (c.burnt_colour[1] - m) * k,
			m + (c.burnt_colour[2] - m) * k, 1.0f);   // DESIGN: red, green, blue
		DrawShape::UnitDef(g.defId, g.team, true, false);
		glColor4f(1.0f, 1.0f, 1.0f, 1.0f);   // DESIGN: white again
		glPolygonOffset(0.0f, 0.0f);
	}
	glPopMatrix();
}

} // namespace

WorldMatrices::WorldMatrices() {
	glMatrixMode(GL_PROJECTION);
	glPushMatrix();
	glLoadMatrixf(camera->GetProjectionMatrix());
	glMatrixMode(GL_MODELVIEW);
	glPushMatrix();
	glLoadMatrixf(camera->GetViewMatrix());
}

WorldMatrices::~WorldMatrices() {
	glMatrixMode(GL_PROJECTION);
	glPopMatrix();
	glMatrixMode(GL_MODELVIEW);
	glPopMatrix();
}

void DrawColoured(std::span<const ReclaimVertex> vertices, uint32_t mode) {
	if (vertices.empty()) return;
	auto& buffer = RenderBuffer::GetTypedRenderBuffer<VA_TYPE_C>();
	for (const ReclaimVertex& v : vertices) {
		buffer.AddVertex({float3(v.pos[0], v.pos[1], v.pos[2]),
			SColor(v.rgba[0], v.rgba[1], v.rgba[2], v.rgba[3])});   // DESIGN: x, y, z and red, green, blue, alpha
	}
	Shader::IProgramObject& shader = buffer.GetShader();
	shader.Enable();
	buffer.DrawArrays(mode);
	shader.Disable();
}

void System::DrawWorldPhase(const DrawContext& ctx) {
	for (int i = 0; i < static_cast<int>(Part::Count); ++i)
		if ((hosted & (1u << i)) == 0) DrawPart(static_cast<Part>(i), ctx);
}

void System::SetHosted(Part part, bool on) {
	const uint32_t bit = 1u << static_cast<int>(part);
	hosted = on ? (hosted | bit) : (hosted & ~bit);
}

bool System::DrawHosted(Part part) {
	if (view == nullptr || (hosted & (1u << static_cast<int>(part))) == 0) return false;
	DrawPart(part, DrawContext{DrawPhase::World, *view, DrawPhases::Facts()});
	return true;
}

void System::DrawPart(Part part, const DrawContext& ctx) {
	if (!prepared || frontend) return;
	switch (part) {
		case Part::Puff: DrawPuffs(); break;
		case Part::Criteria:
			if (criteriaOn) {
				DrawDying();
				DrawCriteriaPools(ctx);
			}
			break;
		case Part::Beams:
			if (buildOn && beamsDrawable) {
				floorRenderer.Draw(floors, ctx.facts, clock.now);
				DrawRaceWork(false);
				beamRenderer.Draw(beams.beams, ctx.facts, clock.now);
				DrawRaceWork(true);
				DrawSites();
			}
			break;
		case Part::Stream: DrawStream(); break;
		case Part::Count: break;
	}
}

// what is there, plus its own brightness times the puff
void System::DrawPuffs() {
	if (fog.puffs.empty()) return;
	triangles.clear();
	for (const Puff& p : fog.puffs) PuffTriangles(p, config.fog_puff, triangles);
	const WorldMatrices matrices;
	using namespace GL::State;
	auto state = GL::SubState(Blending(GL_TRUE), BlendFunc(GL_DST_COLOR, GL_ONE), DepthTest(GL_TRUE), DepthFunc(GL_LEQUAL),
		DepthMask(GL_FALSE), Culling(GL_FALSE));
	DrawColoured(triangles, GL_TRIANGLES);
}

void System::DrawDying() {
	if (criteria.dying.empty()) return;
	const WorldMatrices matrices;
	using namespace GL::State;
	auto state = GL::SubState(DepthTest(GL_TRUE), DepthFunc(GL_LEQUAL), DepthMask(GL_TRUE));
	for (const Dying& g : criteria.dying) {
		if (g.hull || clock.now > g.until || !DrawSight::PosSeen(g.pos.x, g.pos.y, g.pos.z)) continue;
		if (drawCull && !camera->InView(float3(g.pos.x, g.pos.y, g.pos.z), g.radius)) continue;
		DrawGhost(g, config.criteria, clock.now);
	}
}

void System::DrawCriteriaPools(const DrawContext& ctx) {
	for (const CriteriaPool p : POOL_ORDER) {
		const int i = static_cast<int>(p);
		if (drawable[i]) particles[i].Draw(criteria.pools[i], ctx.facts, clock.now);
	}
}

// Only the legacy material needs a separate ghost. The native shader already shades the live animated model.
void System::DrawSites() {
	for (const SiteDraw& site : sites) {
		if (UnitArtShade::Shades(site.defId)) continue;
		const SiteStyle style = ActiveSiteStyle(config.site_ghost, site.progress);
		DrawSiteModel(site.defId, site.team, style.rgb, style.model, site.pos.x, site.pos.y, site.pos.z, site.facing, 1.0f);
	}
	ghostsDrawn += static_cast<uint32_t>(sites.size());
}

void System::DrawRaceWork(bool light) {
	const auto& triangles = light ? race.light : race.veil;
	if (triangles.empty()) return;
	const WorldMatrices matrices;
	using namespace GL::State;
	auto state = GL::SubState(Blending(GL_TRUE), BlendFunc(GL_SRC_ALPHA, light ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA), DepthTest(GL_TRUE),
		DepthFunc(GL_LEQUAL), DepthMask(GL_FALSE), Culling(GL_FALSE));
	DrawColoured(triangles, GL_TRIANGLES);
}

void System::DrawStream() {
	if (!buildOn || reclaim.particles.empty()) return;
	const WorldMatrices matrices;
	using namespace GL::State;
	auto state = GL::SubState(Blending(GL_TRUE), BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA), DepthTest(GL_TRUE),
		DepthFunc(GL_LEQUAL), DepthMask(GL_FALSE), Culling(GL_FALSE), LineWidth(Stream::RIBBON_WIDTH));
	DrawColoured(lines, GL_LINES);
	DrawColoured(reclaim.vertices, GL_TRIANGLES);
}

} // namespace KT1::FxBuild
