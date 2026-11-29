/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild: the GL half of the site ghost (SiteGhostDraw.h; LUA-FREE D15; DrawModel, DrawNeighbour and DrawReach of
// LuaUI/lib/site_ghost.lua). Only the model is drawn by this system (the construction look); the placement widgets, still
// Lua, will call the other two when they are ported.

#include "Game/KT1/Draw/FxBuild/SiteGhostDraw.h"

#include <vector>

#include "Game/KT1/Draw/FxBuild/FxBuildGl.h"
#include "Game/KT1/Host/DrawShape.h"
#include "Map/Ground.h"
#include "Rendering/GL/SubState.h"
#include "Rendering/GL/myGL.h"

namespace KT1::FxBuild {
namespace {

constexpr float QUARTER_TURN = 90.0f;     // DESIGN: degrees per facing
constexpr float NEIGHBOUR_PAD = 4.0f;     // DESIGN: DrawNeighbour, elmos the outline is wider than the footprint
constexpr float LINK_FILL_ALPHA = 0.22f;  // DESIGN
constexpr float LINK_WIDTH = 3.0f;        // DESIGN: pixels
constexpr float PLAIN_WIDTH = 1.5f;       // DESIGN
constexpr float REACH_WIDTH = 2.0f;       // DESIGN
constexpr float REACH_LIFT = 4.0f;        // DESIGN: elmos above the ground

ReclaimVertex At(float x, float y, float z, const float* rgb, float alpha) {
	return {{x, y, z}, {rgb[0], rgb[1], rgb[2], alpha}};   // DESIGN: red, green, blue
}

} // namespace

// the model in one colour: raw state draws the geometry in the colour set here, without textures or team colour
void DrawSiteModel(int32_t defId, int32_t team, const float (&rgb)[3], float alpha, float x, float y, float z,
	int32_t facing, float scale) {
	const WorldMatrices matrices;
	using namespace GL::State;
	auto state = GL::SubState(Blending(GL_TRUE), BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA), DepthTest(GL_TRUE),
		DepthMask(GL_FALSE), Culling(GL_TRUE), CullFace(GL_BACK));
	glDisable(GL_TEXTURE_2D);   // as the Lua's gl.Texture(false): an earlier drawer's texture is not the ghost's
	glColor4f(rgb[0], rgb[1], rgb[2], alpha);   // DESIGN: red, green, blue
	glPushMatrix();
	glTranslatef(x, y, z);
	glRotatef(QUARTER_TURN * static_cast<float>(facing), 0.0f, 1.0f, 0.0f);
	if (scale != 1.0f) glScalef(scale, scale, scale);
	DrawShape::UnitDef(defId, team, true, false);
	glPopMatrix();
	glColor4f(1.0f, 1.0f, 1.0f, 1.0f);   // DESIGN: white again
}

void DrawNeighbour(const SiteGhostConfig& c, float x, float y, float z, float width, float depth, const float* linkRgb) {
	const float* rgb = linkRgb != nullptr ? linkRgb : c.neighbour_rgb;
	const float h = y + c.lift;
	const float hw = (width + NEIGHBOUR_PAD) * 0.5f, hd = (depth + NEIGHBOUR_PAD) * 0.5f;   // DESIGN: half sides
	const float alpha = linkRgb != nullptr ? c.linked_alpha : c.neighbour_alpha;
	const WorldMatrices matrices;
	using namespace GL::State;
	auto state = GL::SubState(Blending(GL_TRUE), BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA),
		Culling(GL_FALSE), LineWidth(linkRgb != nullptr ? LINK_WIDTH : PLAIN_WIDTH));
	const auto corner = [&](float sx, float sz, float a) { return At(x + sx * hw, h, z + sz * hd, rgb, a); };
	if (linkRgb != nullptr) {
		const ReclaimVertex fill[] = {corner(-1, -1, LINK_FILL_ALPHA), corner(1, -1, LINK_FILL_ALPHA),
			corner(1, 1, LINK_FILL_ALPHA), corner(-1, -1, LINK_FILL_ALPHA), corner(1, 1, LINK_FILL_ALPHA),
			corner(-1, 1, LINK_FILL_ALPHA)};
		DrawColoured(fill, GL_TRIANGLES);
	}
	const ReclaimVertex outline[] = {corner(-1, -1, alpha), corner(1, -1, alpha), corner(1, 1, alpha), corner(-1, 1, alpha)};
	DrawColoured(outline, GL_LINE_LOOP);
}

void DrawReach(const SiteGhostConfig& c, std::span<const Segment> segments) {
	if (segments.empty()) return;
	std::vector<ReclaimVertex> ends;
	ends.reserve(segments.size() * 2);   // DESIGN: two ends a segment
	const auto end = [&c](float x, float z) {
		return At(x, CGround::GetHeightReal(x, z, false) + REACH_LIFT, z, c.reach_rgb, c.reach_alpha);
	};
	for (const Segment& s : segments) {
		ends.push_back(end(s.x0, s.z0));
		ends.push_back(end(s.x1, s.z1));
	}
	const WorldMatrices matrices;
	using namespace GL::State;
	auto state = GL::SubState(Blending(GL_TRUE), BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA), LineWidth(REACH_WIDTH));
	DrawColoured(ends, GL_LINES);
}

} // namespace KT1::FxBuild
