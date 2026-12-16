/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UNITDRAW: which of the engine's model texture batches take our unit shading, and each one's normal map (LUA-FREE
// D06b; the def pass and the texture names of LuaRules/Gadgets/gfx_unit_shader.lua). The engine's model pass binds its
// textures once per texture type and draws every model of that type in one batch, so the shading is chosen per texture
// type: a type whose definitions disagree cannot be drawn that way and is reported. Engine-free. Read by
// Draw/UnitMaterial/UnitArtShade.cpp (docs/engine/rules/unitmaterial.md, D06b).

#ifndef KT1_CORE_UNIT_MATERIAL_ART_TABLE_H
#define KT1_CORE_UNIT_MATERIAL_ART_TABLE_H

#include <string>
#include <string_view>
#include <vector>

namespace KT1::Core::UnitMaterial {

// DESIGN: owner-approved visual proportions (2026-12-16), relative to the
// finished KT1 models. The quadruped is sized by projected body area.
constexpr float CommanderScale(std::string_view model) {
	if (model == "t0_land_cmd_a") return 0.80f;
	if (model == "t0_land_cmd_x") return 1.95f;
	if (model == "t0_land_cmd_y") return 0.73f;
	if (model == "t0_land_cmd_z") return 0.90f;
	return 1.0f;
}

// one unit definition and its model
struct ArtDef {
	int defId = 0;
	int textureType = 0;       // the model's texture batch
	bool art = false;          // its custom parameter (config shader_param) is "1"
	std::string artModel;      // custom parameter art_model, empty without one
	std::string modelPath;     // the model's path, else its name
};

enum class ArtFault {
	None,
	Mixed,         // the type has definitions with and without our shading
	TwoNormals,    // two definitions with our shading name different normal maps
};

struct ArtType {
	int textureType = 0;
	std::string normalMap;     // empty without our shading
	ArtFault fault = ArtFault::None;
	int defId = 0;             // the lowest definition that takes our shading
	int faultDefId = 0;        // the definition that disagrees with it (0 without a fault)
};

// the gadget's rule: art_model, else the model path, without a leading "objects3d/" and a trailing ".s3o"
std::string NormalMapPath(std::string_view artModel, std::string_view modelPath);

// the texture types with at least one definition that takes our shading, ascending; independent of the order given.
// A faulty type keeps the first definition's normal map and is not to be shaded.
std::vector<ArtType> BuildArtTable(std::vector<ArtDef> defs);

} // namespace KT1::Core::UnitMaterial

#endif
