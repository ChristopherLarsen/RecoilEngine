/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The overview map's ground picture, made once a map from the textures the ground is drawn with (Core/MinimapTerrain/Cartographic.h).
#include "Game/KT1/Draw/TerrainStack/GroundPicture.h"

#include <algorithm>
#include <vector>

#include "Game/KT1/Core/MinimapTerrain/Cartographic.h"
#include "Map/ReadMap.h"
#include "Rendering/Env/ISky.h"
#include "Rendering/Env/SkyLight.h"
#include "Rendering/Env/SunLighting.h"
#include "Rendering/Env/WaterRendering.h"
#include "Rendering/GL/myGL.h"
#include "Sim/Misc/GlobalConstants.h"
#include "System/Log/ILog.h"
#include "System/Misc/SpringTime.h"

namespace KT1::TerrainStack {
namespace {

namespace T = Core::MinimapTerrain;
constexpr int SIZE = 512;   // DESIGN: texels a side
constexpr int RGBA = 4;     // DESIGN: bytes a texel

// a bound texture's level, as 8-bit RGBA
T::Image Read(GLenum target, int level, int& slices) {
	T::Image out;
	GLint w = 0, h = 0, d = 0;
	glGetTexLevelParameteriv(target, level, GL_TEXTURE_WIDTH, &w);
	glGetTexLevelParameteriv(target, level, GL_TEXTURE_HEIGHT, &h);
	glGetTexLevelParameteriv(target, level, GL_TEXTURE_DEPTH, &d);
	slices = std::max(d, 1);
	if (w <= 0 || h <= 0) return out;
	out.w = w;
	out.h = h * slices;         // the slices stand under one another
	out.rgba.resize(static_cast<size_t>(out.w) * out.h * RGBA);
	glPixelStorei(GL_PACK_ALIGNMENT, 1);
	glGetTexImage(target, level, GL_RGBA, GL_UNSIGNED_BYTE, out.rgba.data());
	glPixelStorei(GL_PACK_ALIGNMENT, 4);     // DESIGN: GL's default
	return out;
}
T::Image Read2D(uint32_t texture) {
	int slices = 0;
	glBindTexture(GL_TEXTURE_2D, texture);
	auto out = Read(GL_TEXTURE_2D, 0, slices);
	glBindTexture(GL_TEXTURE_2D, 0);
	return out;
}

// every layer's 1 x 1 level, the colour terrain_stack.frag is left with far away
std::vector<T::Colour> MeanColours(uint32_t layers) {
	std::vector<T::Colour> out;
	glBindTexture(GL_TEXTURE_2D_ARRAY, layers);
	GLint w = 0, h = 0;
	glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY, 0, GL_TEXTURE_WIDTH, &w);
	glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY, 0, GL_TEXTURE_HEIGHT, &h);
	int level = 0, slices = 0;
	for (int side = std::max(w, h); side > 1; side /= 2) ++level;     // DESIGN: GL's level size rule
	const auto mean = Read(GL_TEXTURE_2D_ARRAY, level, slices);
	glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
	if (mean.w == 1 && mean.h == slices)
		for (int k = 0; k < slices; ++k) out.push_back({mean.At(0, k, 0), mean.At(0, k, 1), mean.At(0, k, 2)});   // DESIGN: red, green, blue
	return out;
}

} // namespace

uint32_t MakeGroundPicture(uint32_t mapPicture) {
	const Stack* stack = nullptr;
	const Textures* tex = nullptr;
	if (readMap == nullptr || !Settled(stack, tex)) return 0;
	const spring_time start = spring_gettime();
	std::vector<T::Colour> colours;
	if (stack != nullptr) {
		T::Ground g;
		g.layers = MeanColours(tex->layers);
		for (size_t m = 0; m < stack->masks.size() && m < g.masks.size(); ++m) g.masks[m] = Read2D(tex->masks[m]);
		if (stack->topTile > 0.0f) g.top = Read2D(tex->top);
		g.topTile = stack->topTile;
		g.topStrength = stack->topStrength;
		g.topBlends = stack->topMode == 1;     // DESIGN: Stack::topMode, 1 alpha
		g.sizeX = static_cast<float>(mapDims.mapx * SQUARE_SIZE);
		g.sizeZ = static_cast<float>(mapDims.mapy * SQUARE_SIZE);
		colours = T::MixGround(g, SIZE);
	}
	const bool layers = !colours.empty();
	if (!layers) colours = T::FromPicture(Read2D(mapPicture), SIZE);     // the engine draws this map's ground from one picture
	if (colours.empty()) colours.assign(static_cast<size_t>(SIZE) * SIZE, {0.4f, 0.4f, 0.4f});     // DESIGN: no colours at all: grey, with the contours
	const auto& s = waterRendering->surfaceColor;
	const auto& ambient = sunLighting->groundAmbientColor;
	const auto& diffuse = sunLighting->groundDiffuseColor;
	const float light = T::LevelLight({ambient.x, ambient.y, ambient.z}, {diffuse.x, diffuse.y, diffuse.z}, ISky::GetSky()->GetLight()->GetLightDir().y);
	const auto img = T::BuildImage(colours, SIZE, readMap->GetCornerHeightMapUnsynced(), mapDims.mapx, mapDims.mapy, 0.0f, {s[0], s[1], s[2]}, light);   // the water line: the converter puts the map's water elevation at the plane
	GLuint texture = 0;
	glGenTextures(1, &texture);
	glBindTexture(GL_TEXTURE_2D, texture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, SIZE, SIZE, 0, GL_RGBA, GL_UNSIGNED_BYTE, img.data());
	glBindTexture(GL_TEXTURE_2D, 0);
	LOG("[MAPGROUND] overview map from %s, level ground lit %.2f, %.1f ms", layers ? "the ground's layers" : "the map's own picture", light, (spring_gettime() - start).toMilliSecsf());
	return texture;
}

} // namespace KT1::TerrainStack
