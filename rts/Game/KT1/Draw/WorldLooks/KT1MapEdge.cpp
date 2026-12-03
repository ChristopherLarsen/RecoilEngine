/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: MapEdge (version 1), WORLDDRAW family: a ring of terrain beyond the map's edges, the height field and the minimap
// colours mirrored about the edge, bent down, darkened and faded into the fog colour.
//
// Replaces:   gfx_map_edge.lua. The widget stands down.
// Switch:     mod option kt1_mapedge, family kt1_fam_worlddraw. Unsynced, look only.
// Player:     config KardashevMapEdge 1 (default 0), or the mod option terlook_edge=1, as the widget.
// Draws:      WorldPreUnit: two meshes built once (64 elmo cells)
// Doc:        game-build docs/engine/rules/worldlooks.md

#include <algorithm>
#include <cmath>
#include <vector>

#include "LookConfig.h"

#include "Game/GameSetup.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/Host/HudMarks.h"
#include "Game/KT1/KT1Register.h"
#include "Map/MapInfo.h"
#include "Map/ReadMap.h"
#include "Rendering/Env/ISky.h"
#include "Rendering/GL/myGL.h"

namespace KT1 {
namespace {

constexpr const char* NAME = "MapEdge";
constexpr float CELL = 64.0f;             // DESIGN: mesh cell, elmos
constexpr float RING_FRAC = 0.30f;        // DESIGN: ring width as a share of the longer map side
constexpr float SEA_DARK = 0.45f;         // DESIGN: the sea ring is the plane colour times this
constexpr float BRIGHT = 0.40f;           // DESIGN: colour multiplier at the edge
constexpr float BEND = 3200.0f;           // DESIGN: curvature radius, elmos
constexpr float FADE_START = 0.35f;       // DESIGN: share of the ring where the fade into the fog colour begins
constexpr float SEA_DROP = 0.5f;          // DESIGN: elmos under the water
constexpr float HALF = 0.5f;              // DESIGN: halves

struct Vertex { float x, y, z, u, v, r, g, b; };
float Mirror(float v, float size) { return v < 0.0f ? -v : v > size ? 2.0f * size - v : v; }   // DESIGN: about the edge

class MapEdgeRule: public Rule, public DrawSystem {
public:
	MapEdgeRule(): Rule({NAME, 1, false, "gfx_map_edge", false, true}) {}

	void Start() override {
		const auto& options = CGameSetup::GetModOptions();
		const auto it = options.find("terlook_edge");
		wanted = Looks::SettingOn("KardashevMapEdge", false) || (it != options.end() && it->second == "1");
		if (wanted && !Looks::FrontEnd()) DrawPhases::Add(this);
	}
	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return PhaseBit(DrawPhase::WorldPreUnit); }
	int Order() const override { return 7450; }   // DESIGN: WORLDDRAW
	bool Active() const override { return Enabled() && SwitchMode() == Mode::On && wanted; }

	void Draw(const DrawContext& ctx) override {
		if (land.empty() && sea.empty()) Build(ctx.view);
		glEnable(GL_DEPTH_TEST);
		glDisable(GL_TEXTURE_2D);
		Paint(sea);
		const auto texture = readMap == nullptr ? 0 : readMap->GetMiniMapTexture();
		if (texture != 0) {
			glEnable(GL_TEXTURE_2D);
			glBindTexture(GL_TEXTURE_2D, texture);
			Paint(land);
			glBindTexture(GL_TEXTURE_2D, 0);
			glDisable(GL_TEXTURE_2D);
		}
		glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
	}
	void Kill() override {
		land.clear();
		sea.clear();
	}

private:
	static void Paint(const std::vector<Vertex>& mesh) {
		if (mesh.empty()) return;
		glEnableClientState(GL_VERTEX_ARRAY);
		glEnableClientState(GL_TEXTURE_COORD_ARRAY);
		glEnableClientState(GL_COLOR_ARRAY);
		glVertexPointer(3, GL_FLOAT, sizeof(Vertex), &mesh[0].x);      // DESIGN: x, y, z
		glTexCoordPointer(2, GL_FLOAT, sizeof(Vertex), &mesh[0].u);    // DESIGN: u, v
		glColorPointer(3, GL_FLOAT, sizeof(Vertex), &mesh[0].r);       // DESIGN: r, g, b
		glDrawArrays(GL_QUADS, 0, static_cast<GLsizei>(mesh.size()));
		glDisableClientState(GL_COLOR_ARRAY);
		glDisableClientState(GL_TEXTURE_COORD_ARRAY);
		glDisableClientState(GL_VERTEX_ARRAY);
	}
	void Build(const DrawView& view) {
		const auto map = HudMarks::Map();
		const float ring = std::min(std::max(map.x, map.z) * RING_FRAC, std::min(map.x, map.z));
		float3 fog(0.7f, 0.78f, 0.86f), water(0.07f, 0.12f, 0.14f);    // DESIGN
		if (const auto& sky = ISky::GetSky()) fog = float3(sky->fogColor);
		if (mapInfo != nullptr && mapInfo->water.hasWaterPlane) water = float3(mapInfo->water.planeColor) * SEA_DARK;
		const auto put = [&](std::vector<Vertex>& out, float x, float z, bool wet) {
			const float xm = Mirror(x, map.x), zm = Mirror(z, map.z);
			const float dx = std::max({-x, x - map.x, 0.0f}), dz = std::max({-z, z - map.z, 0.0f}), d = std::max(dx, dz);
			const float s = std::clamp((d / ring - FADE_START) / (1.0f - FADE_START), 0.0f, 1.0f);
			const float t = s * s * (3.0f - 2.0f * s);                 // DESIGN: smoothstep
			const float bend = d * d / (2.0f * BEND);                  // DESIGN: halves
			const float3 c = wet ? water * (1.0f - t) + fog * t : float3(BRIGHT, BRIGHT, BRIGHT) * (1.0f - t) + fog * t;
			out.push_back({x, wet ? -bend - SEA_DROP : view.GroundHeight(xm, zm) - bend, z, xm / map.x, zm / map.z, c.x, c.y, c.z});
		};
		for (float x = -ring; x <= map.x + ring - CELL; x += CELL) {
			for (float z = -ring; z <= map.z + ring - CELL; z += CELL) {
				if (x + CELL > 0.0f && x < map.x && z + CELL > 0.0f && z < map.z) continue;   // only cells outside the map
				const bool wet = view.GroundHeight(Mirror(x + CELL * HALF, map.x), Mirror(z + CELL * HALF, map.z)) < 0.0f;
				auto& out = wet ? sea : land;
				put(out, x, z, wet);
				put(out, x + CELL, z, wet);
				put(out, x + CELL, z + CELL, wet);
				put(out, x, z + CELL, wet);
			}
		}
	}

	std::vector<Vertex> land, sea;
	bool wanted = false;
};

} // namespace

KT1_REGISTER_SYSTEM(MapEdge, 7450, MapEdgeRule)

} // namespace KT1
