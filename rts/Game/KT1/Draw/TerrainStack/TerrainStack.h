/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system TerrainStack (RND-001 v2 R3, R4, R6, R8): the map's ground stack, read from maps/<map>_stack.json, and the
// GL textures made from it. Shared by KT1TerrainStack.cpp (the system, the shader and Spring.KT1.TerrainStack) and
// StackLoad.cpp (the JSON and PNG reading and the uploads). Draw only; no sim state.

#ifndef KT1_DRAW_TERRAIN_STACK_H
#define KT1_DRAW_TERRAIN_STACK_H

#include <cstdint>
#include <string>
#include <vector>

namespace Shader { struct IProgramObject; }

namespace KT1 {
namespace TerrainStack {

// SceneDress requests its border before the ground pass. Keep its mesh fallback unless the
// player's terrain shader actually applied the inset in this frame.
void RequestRing();
bool DrewRing();
void SetDecalRing(Shader::IProgramObject* program);

constexpr int MAX_LAYERS = 9;     // PARITY:G0-RND strata.middle_strata_max 8, plus the base layer (REQ RND-001 R3)
constexpr int MAX_MASKS = 2;      // PARITY:G0-RND strata.mask_count 2

// texture units the stack takes; the SMF ground uses 0 to 20 (SMFRenderState.cpp), so the stack starts above them
constexpr int UNIT_LAYER = 21;    // DESIGN: albedo array
constexpr int UNIT_NORMAL = 22;   // DESIGN: layer normal array
constexpr int UNIT_MASK0 = 23;    // DESIGN: mask 0 (middle strata 1-4)
constexpr int UNIT_MASK1 = 24;    // DESIGN: mask 1 (middle strata 5-8)
constexpr int UNIT_TOP = 25;      // DESIGN: the top layer
constexpr int UNIT_MAPNRM = 26;   // DESIGN: map-wide normal tiles (array)
constexpr int UNIT_WATER = 27;    // DESIGN: water depth map
constexpr int UNIT_FOG = 20;      // DESIGN: the fog of war mask, the SMF shader's unit (SMFRenderState.cpp)
constexpr int UNIT_INFO = 14;     // DESIGN: the info overlay, the SMF shader's unit (SMFRenderState.cpp infoTex 14)
constexpr int UNIT_SHADOW = 4;    // DESIGN: the engine's shadow depth unit (SMFRenderState.cpp, SupComLuaMapShadows)

struct Layer {
	std::string rule, file, normal;
	float tile = 0.0f;
	float bump = 0.0f;
	int mask = -1;      // -1: the base layer
	int channel = 0;
};

// the json, as pilot_ground.export_stack writes it
struct Stack {
	std::vector<Layer> layers;
	std::vector<std::string> masks, normals;
	int maskSize[2] = {0, 0};
	int normalTiles[2] = {0, 0};
	int normalTileSize = 0;
	int waterSize[2] = {0, 0};
	float secondScale = 1.0f;
	std::string top, water;
	float topTile = 0.0f, topStrength = 0.0f;
	int topMode = 0;                  // stack top.mode: 0 multiply (default), 1 alpha (the original: lerp(colour, top.rgb, top.a))
	std::string vertPath, fragPath;     // the shader stages in the game archive
};

// The shader indexes a row-major array, one slice per normal tile.
inline bool HasNormalGrid(const Stack& stack) {
	const int x = stack.normalTiles[0], z = stack.normalTiles[1];
	return x > 0 && z > 0 && stack.normalTileSize > 0 &&
		static_cast<uint64_t>(x) * static_cast<uint64_t>(z) == stack.normals.size();
}

struct Textures {
	uint32_t layers = 0, normals = 0, masks[MAX_MASKS] = {0, 0}, top = 0, mapNormal = 0, water = 0;
	// bytes on the GPU, mip levels included (RND-001 H, R8)
	uint64_t layerBytes = 0, maskBytes = 0, normalBytes = 0, waterBytes = 0;
};

// reads maps/<stem>_stack.json; false with `why` when it is absent (why empty) or not usable
bool ReadStack(const std::string& stem, Stack& out, std::string& why);
// loads every PNG the stack names and uploads them; false with `why` (what was made is freed)
bool LoadTextures(const Stack& stack, Textures& out, std::string& why);
// puts how each layer's relief catches the sun (its direction, length 1) into the alpha of the layers' colours: the dot product is
// low[k] + alpha * span[k]. False with `why`, and nothing changed, when a layer's two images can't be read or differ in size.
bool BakeSun(const Stack& stack, const Textures& t, const float (&sun)[3], float (&low)[MAX_LAYERS], float (&span)[MAX_LAYERS], std::string& why);
void FreeTextures(Textures& t);
// binds the textures to their units (UNIT_*), or unbinds them
void BindTextures(const Textures& t, bool bind);

// 20-070: the terrain_stack.frag shader path ("fidelity") for an engine GroundDetail value (RND-002 v3 R8: the option's
// 30 / 60 / 120 are low / medium / high). 0 full path, 1 medium (one albedo sample per layer), 2 low (also no layer normal).
inline int FidelityTier(int groundDetail) {
	return groundDetail < 60 ? 2 : (groundDetail < 120 ? 1 : 0);   // PARITY:RND-002 v3 R8 (the three option values 30 / 60 / 120)
}

} // namespace TerrainStack
} // namespace KT1

#endif
