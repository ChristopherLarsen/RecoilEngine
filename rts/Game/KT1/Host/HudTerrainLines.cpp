/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "HudTerrainLines.h"

#include "Game/GameSetup.h"
#include "Game/KT1/Core/HudKit/Format.h"
#include "Game/KT1/Core/HudMarks/Contours.h"
#include "Game/KT1/Data/Json.h"
#include "HudScene.h"
#include "Lua/LuaParser.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Rendering/GL/myGL.h"
#include "Sim/Misc/GlobalConstants.h"
#include "System/FileSystem/VFSHandler.h"

#include <cstdint>
#include <cstdlib>
#include <limits>
#include <vector>

namespace KT1::HudTerrainLines {
namespace {

namespace C = Core::HudMarks;
using HudDraw::Rgba;

constexpr int STEP = 64;                          // PLACEHOLDER: elmos between height samples
constexpr int COARSE = 4;                         // DESIGN: steps between the samples of the lowest and highest ground
constexpr Rgba SHORE{0.93f, 0.86f, 0.62f, 0.95f}; // PLACEHOLDER: sand
constexpr Rgba CONTOUR{0.10f, 0.09f, 0.06f, 0.45f};   // PLACEHOLDER: dark brown, faint
constexpr float OWN_WIDTH = 0.6f, OWN_ALPHA = 0.25f;  // DESIGN: on a map that has its own lines
constexpr float LIFT = 3.0f;                      // DESIGN: elmos above the ground

unsigned mapList = 0, groundList = 0;

float Height(float x, float z) { return CGround::GetHeightReal(x, z, false); }
float MapX() { return static_cast<float>(mapDims.mapx * SQUARE_SIZE); }
float MapZ() { return static_cast<float>(mapDims.mapy * SQUARE_SIZE); }

std::vector<C::Level> PackLevels() {              // mapconfig/map_meta: the terrain generator's own levels
	std::vector<C::Level> out;
	std::vector<std::uint8_t> bytes;
	const int loaded = vfsHandler != nullptr && gameSetup != nullptr
		? vfsHandler->LoadFileInArchiveOf("mapconfig/map_meta.json", gameSetup->MapFileName(), bytes, CVFSHandler::Section::Map) : -1;
	if (loaded >= 0) {
		Data::Node root;
		std::string error;
		if (!Data::ReadObject(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), root, error)) return out;
		const auto* format = root.Find("pack_format");
		const auto* levels = root.Find("levels");
		if (format == nullptr || format->text != "1" || levels == nullptr) return out;
		for (const auto& l: levels->items) {
			const auto* h = l.Find("h");
			const auto* shore = l.Find("shore");
			out.push_back({h == nullptr ? 0.0f : std::strtof(h->text.c_str(), nullptr), shore != nullptr && shore->boolean});
		}
		return out;
	}
	LuaParser parser("mapconfig/map_meta.lua", SPRING_VFS_ZIP, SPRING_VFS_ZIP);
	if (!parser.Execute()) return out;
	const LuaTable levels = parser.GetRoot().SubTable("levels");
	for (int i = 1; levels.KeyExists(i); ++i) {
		const LuaTable l = levels.SubTable(i);
		out.push_back({l.GetFloat("h", 0.0f), l.GetBool("shore", false)});
	}
	return out;
}
std::vector<C::Level> GroundLevels() {
	float low = std::numeric_limits<float>::max(), high = std::numeric_limits<float>::lowest();
	for (int x = 0; x <= static_cast<int>(MapX()); x += STEP * COARSE) {
		for (int z = 0; z <= static_cast<int>(MapZ()); z += STEP * COARSE) {
			const float h = Height(static_cast<float>(x), static_cast<float>(z));
			low = std::min(low, h);
			high = std::max(high, h);
		}
	}
	return C::LevelsOf(low, high);
}
C::Grid Sample() {
	C::Grid g{static_cast<int>(MapX()) / STEP, static_cast<int>(MapZ()) / STEP, STEP, {}};
	for (int j = 0; j <= g.nz; ++j) for (int i = 0; i <= g.nx; ++i) g.heights.push_back(Height(static_cast<float>(i * STEP), static_cast<float>(j * STEP)));
	return g;
}

} // namespace

std::string Build() {
	Free();
	auto levels = PackLevels();
	const bool own = !levels.empty();
	if (!own) levels = GroundLevels();
	const float width = own ? OWN_WIDTH : 1.0f;
	Rgba contour = CONTOUR;
	if (own) contour.a = OWN_ALPHA;
	const auto grid = Sample();
	std::vector<std::vector<C::Segment>> lines;
	size_t count = 0;
	for (const auto& l: levels) {
		lines.push_back(C::Trace(grid, l.height));
		count += lines.back().size();
	}
	const auto list = [&](float shoreWidth, float lineWidth, auto vertex) {
		const unsigned id = glGenLists(1);
		glNewList(id, GL_COMPILE);
		for (size_t i = 0; i < levels.size(); ++i) {
			const auto& c = levels[i].shore ? SHORE : contour;
			glColor4f(c.r, c.g, c.b, c.a);
			glLineWidth((levels[i].shore ? shoreWidth : lineWidth) * width);
			glBegin(GL_LINES);
			for (const auto& s: lines[i]) {
				vertex(s.x1, s.z1, levels[i].height);
				vertex(s.x2, s.z2, levels[i].height);
			}
			glEnd();
		}
		HudScene::End();
		glEndList();
		return id;
	};
	mapList = list(2.0f, 1.0f, [](float x, float z, float) { glVertex3f(x, z, 0.0f); });            // PLACEHOLDER: pixels
	groundList = list(3.0f, 1.5f, [](float x, float z, float h) { glVertex3f(x, std::max(h, Height(x, z)) + LIFT, z); });   // PLACEHOLDER: pixels
	return Core::HudKit::Fmt("terrain lines: %d levels (%s), %d segments", static_cast<int>(levels.size()), own ? "map metadata" : "computed", static_cast<int>(count));
}
void Free() {
	for (unsigned* list: {&mapList, &groundList}) {
		if (*list != 0) glDeleteLists(*list, 1);
		*list = 0;
	}
}
void OnMap() {
	if (mapList == 0) return;
	glPushMatrix();
	glLoadIdentity();
	glTranslatef(0.0f, 1.0f, 0.0f);
	glScalef(1.0f / MapX(), -1.0f / MapZ(), 1.0f);
	glCallList(mapList);
	glPopMatrix();
}
void OnGround() {
	if (groundList == 0) return;
	HudScene::DepthTest(true);
	glCallList(groundList);
	HudScene::DepthTest(false);
}

} // namespace KT1::HudTerrainLines
