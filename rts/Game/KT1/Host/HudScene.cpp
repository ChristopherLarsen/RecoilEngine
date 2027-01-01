/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "HudScene.h"

#include "Game/Camera.h"
#include "Game/GlobalUnsynced.h"
#include "Game/UI/MiniMap.h"
#include "Game/KT1/Core/HudPanels/Reclaim.h"
#include "Game/KT1/Core/Input/Minimap.h"
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Rendering/GL/glExtra.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/Textures/Bitmap.h"
#include "Rendering/Textures/NamedTextures.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalConstants.h"
#include "System/FileSystem/FileSystem.h"
#include "Game/KT1/Core/Common/EcoScale.h"

#include <cmath>
#include <numbers>

namespace KT1::HudScene {
namespace {

void Use(const Rgba& c, float width) {
	glColor4f(c.r, c.g, c.b, c.a);
	glLineWidth(width);
}
bool Bound(const std::string& file, const Rgba& c) {
	glEnable(GL_TEXTURE_2D);
	if (!CNamedTextures::Bind(file)) {
		glDisable(GL_TEXTURE_2D);
		return false;
	}
	glColor4f(c.r, c.g, c.b, c.a);
	return true;
}
void Unbind() {
	glBindTexture(GL_TEXTURE_2D, 0);
	glDisable(GL_TEXTURE_2D);
}

} // namespace

void DepthTest(bool on) { on ? glEnable(GL_DEPTH_TEST) : glDisable(GL_DEPTH_TEST); }
void GroundCircle(const Rgba& c, float width, const Spot& at, float radius, int parts) {
	glLineWidth(width);
	glSurfaceCircle(float3(at.x, at.y, at.z), radius, SColor(c.r, c.g, c.b, c.a), parts);
}
void Lines(const Rgba& c, float width, std::initializer_list<Spot> ends) {
	Use(c, width);
	glBegin(GL_LINES);
	for (const auto& p: ends) glVertex3f(p.x, p.y, p.z);
	glEnd();
}
void Loop(const Rgba& c, float width, std::initializer_list<Spot> corners) {
	Use(c, width);
	glBegin(GL_LINE_LOOP);
	for (const auto& p: corners) glVertex2f(p.x, p.y);
	glEnd();
}
void Triangle(const Rgba& c, float x, float y, float degrees, const Spot (&corners)[3]) {
	glColor4f(c.r, c.g, c.b, c.a);
	glPushMatrix();
	glTranslatef(x, y, 0.0f);
	glRotatef(degrees, 0.0f, 0.0f, 1.0f);
	glBegin(GL_TRIANGLES);
	for (const auto& p: corners) glVertex3f(p.x, p.y, 0.0f);
	glEnd();
	glPopMatrix();
}
void Sprite(const std::string& file, const Rgba& c, float x, float y, float half, float degrees) {
	if (!Bound(file, c)) return;
	glPushMatrix();
	glTranslatef(x, y, 0.0f);
	glRotatef(degrees, 0.0f, 0.0f, 1.0f);
	glBegin(GL_QUADS);                       // the engine's images are stored flipped
	glTexCoord2f(0.0f, 1.0f); glVertex2f(-half, -half);
	glTexCoord2f(1.0f, 1.0f); glVertex2f(half, -half);
	glTexCoord2f(1.0f, 0.0f); glVertex2f(half, half);
	glTexCoord2f(0.0f, 0.0f); glVertex2f(-half, half);
	glEnd();
	glPopMatrix();
	Unbind();
}
void GroundDisc(const Rgba& c, const Spot& at, float radius, int parts) {
	constexpr float TURN = 2.0f * std::numbers::pi_v<float>;   // DESIGN: a full turn
	constexpr int BANDS = 10;                                  // DESIGN: rings of quads, so the fill follows the ground
	const auto put = [&](int band, int i) {
		const float a = static_cast<float>(i % parts) / static_cast<float>(parts) * TURN, r = radius * static_cast<float>(band) / BANDS;
		const float x = at.x + std::cos(a) * r, z = at.z + std::sin(a) * r;
		glVertex3f(x, CGround::GetHeightAboveWater(x, z, false), z);
	};
	glColor4f(c.r, c.g, c.b, c.a);
	for (int band = 0; band < BANDS; ++band) {
		glBegin(GL_TRIANGLE_STRIP);
		for (int i = 0; i <= parts; ++i) {
			put(band, i);
			put(band + 1, i);
		}
		glEnd();
	}
}
void GroundSprite(const std::string& file, const Rgba& c, const Spot& at, float half) {
	if (!Bound(file, c)) return;
	glBegin(GL_QUADS);
	glTexCoord2f(0.0f, 1.0f); glVertex3f(at.x - half, at.y, at.z + half);
	glTexCoord2f(1.0f, 1.0f); glVertex3f(at.x + half, at.y, at.z + half);
	glTexCoord2f(1.0f, 0.0f); glVertex3f(at.x + half, at.y, at.z - half);
	glTexCoord2f(0.0f, 0.0f); glVertex3f(at.x - half, at.y, at.z - half);
	glEnd();
	Unbind();
}
void MapRing(const Rgba& c, float x, float z, float radius, int parts) {
	constexpr float TURN = 2.0f * std::numbers::pi_v<float>;   // DESIGN: a full turn
	glPushMatrix();
	glLoadIdentity();
	glTranslatef(0.0f, 1.0f, 0.0f);
	glScalef(1.0f / static_cast<float>(mapDims.mapx * SQUARE_SIZE), -1.0f / static_cast<float>(mapDims.mapy * SQUARE_SIZE), 1.0f);
	glColor4f(c.r, c.g, c.b, c.a);
	glBegin(GL_LINE_LOOP);
	for (int i = 0; i < parts; ++i) {
		const float a = static_cast<float>(i) / static_cast<float>(parts) * TURN;
		glVertex3f(x + std::cos(a) * radius, z + std::sin(a) * radius, 0.0f);
	}
	glEnd();
	glPopMatrix();
}
void End() {
	glLineWidth(1.0f);
	glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
}

Spot OnScreen(const Spot& at) {
	const auto p = camera->CalcViewPortCoordinates(float3(at.x, at.y, at.z));
	return {p.x, p.y, p.z};
}
constexpr float MIN_RECLAIM = 10.0f;   // in the original's mass: a label exists from this much
std::vector<Wreck> WrecksInView() {
	std::vector<Wreck> out;
	const float width = static_cast<float>(mapDims.mapx * SQUARE_SIZE), depth = static_cast<float>(mapDims.mapy * SQUARE_SIZE);
	const auto& bounds = Core::TerrainTypes::PathBounds();
	const float fullMap[4] = {};
	for (const int id: featureHandler.GetActiveFeatureIDs()) {
		const auto* f = featureHandler.GetFeature(id);
		// port 02-052 #3: unreclaimable or indestructible features carry no label (PARITY: 02-052)
		if (f == nullptr || f->noDraw || f->def->geoThermal || !f->def->reclaimable || !f->def->destructable || f->resources.metal < Core::Eco().Mass(MIN_RECLAIM)) continue;
		if (!gu->spectatingFullView && !f->IsInLosForAllyTeam(gu->myAllyTeam)) continue;
		if (!bounds.Contains(f->pos.x, f->pos.z) || !Core::HudPanels::InReclaimArea(f->pos.x, f->pos.z, width, depth, fullMap) || !camera->InView(f->drawMidPos, 0.0f)) continue;
		out.push_back({{f->pos.x, f->pos.y, f->pos.z}, f->resources.metal});
	}
	return out;
}

std::optional<Spot> Ground(float x, float y) {
	const int at = static_cast<int>(x), down = static_cast<int>(y), up = globalRendering->viewSizeY - 1 - down;
	if (minimap != nullptr && !minimap->GetMinimized()) {
		const int px = minimap->GetPosX() - globalRendering->viewPosX, py = minimap->GetPosY() - globalRendering->viewPosY;
		if (at >= px && at < px + minimap->GetSizeX() && up >= py && up < py + minimap->GetSizeY()) {
			const auto p = minimap->GetMapPosition(at + globalRendering->viewPosX, down);
			return Spot{p.x, Core::Input::MapPointHeight(CGround::GetHeightReal(p.x, p.z, false)), p.z};
		}
	}
	return HudUnits::Ground(at, down);
}
void SavePicture(int width, int height, const std::string& file) {
	if (width <= 0 || height <= 0) return;
	CBitmap picture;
	picture.Alloc(width, height);
	glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, picture.GetRawMem());
	picture.ReverseYAxis();
	picture.Save(file, true);
}
void MakeFolder(const std::string& folder) { FileSystem::CreateDirectory(folder); }

} // namespace KT1::HudScene
