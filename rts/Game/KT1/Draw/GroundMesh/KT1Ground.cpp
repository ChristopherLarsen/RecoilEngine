/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 read rule for RND-006 v4 R12 (game-build requirements/released/RND-006-v4.md): the ground mesh's triangles by area, so a
// test can compare flat and relief ground. One small unsynced API table; it changes nothing.
//
// Spring.KT1.Ground  MeshStats(x1, z1, x2, z2) -> { patches, triangles, passes, patchElmos, list = { { x, z, triangles }, ... } }
//                    The ROAM mesh's patches (Map/SMF/ROAM/SupComMeshStats.h) that overlap the rectangle (elmos), as drawn in the
//                    last normal pass: patches drawn, their triangles in all, the normal passes counted so far, a patch's side
//                    in elmos, and each overlapping patch's corner (elmos) with its triangles (0: not drawn). Nil before the
//                    first ROAM pass (the basic mesh drawer, or a headless engine, records nothing).
//
// Determinism: draw only; no sim state is read or written.

#include <algorithm>

#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Rule.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Map/SMF/ROAM/SupComMeshStats.h"

namespace KT1 {
namespace GroundMesh {
namespace {

int LMeshStats(lua_State* L) {
	namespace M = SupComMeshStats;
	const float x1 = luaL_checkfloat(L, 1), z1 = luaL_checkfloat(L, 2);
	const float x2 = luaL_checkfloat(L, 3), z2 = luaL_checkfloat(L, 4);
	if (M::passes == 0 || M::patchElmos <= 0 || M::tris.empty()) return 0;
	const float side = static_cast<float>(M::patchElmos);
	const auto cell = [side](float v, int count) { return std::clamp(static_cast<int>(v / side), 0, count - 1); };
	const int ax = cell(std::min(x1, x2), M::numX), bx = cell(std::max(x1, x2), M::numX);
	const int az = cell(std::min(z1, z2), M::numZ), bz = cell(std::max(z1, z2), M::numZ);
	double triangles = 0.0;
	int patches = 0, n = 0;
	lua_newtable(L);
	lua_pushstring(L, "list");
	lua_newtable(L);
	for (int z = az; z <= bz; ++z) {
		for (int x = ax; x <= bx; ++x) {
			const uint32_t t = M::tris[static_cast<size_t>(z) * static_cast<size_t>(M::numX) + static_cast<size_t>(x)];
			triangles += t;
			patches += t > 0 ? 1 : 0;
			lua_newtable(L);
			LuaPushNamedNumber(L, "x", static_cast<float>(x) * side);
			LuaPushNamedNumber(L, "z", static_cast<float>(z) * side);
			LuaPushNamedNumber(L, "triangles", static_cast<float>(t));
			lua_rawseti(L, -2, ++n);     // DESIGN: a list from 1
		}
	}
	lua_rawset(L, -3);     // DESIGN: the list under its key
	LuaPushNamedNumber(L, "patches", static_cast<float>(patches));
	LuaPushNamedNumber(L, "triangles", static_cast<float>(triangles));
	LuaPushNamedNumber(L, "passes", static_cast<float>(M::passes));
	LuaPushNamedNumber(L, "patchElmos", side);
	return 1;
}

class GroundRule : public Rule {
public:
	GroundRule() : Rule({"Ground", 1, false, "(RND-006 R12 read)", true, false, false, Core::Registry::Persist::Stateless}) {}
	void PushLua(lua_State* L) override {
		if (CLuaHandle::GetHandleSynced(L)) return;     // draw state: nothing for synced code
		LuaPushRawNamedCFunc(L, "MeshStats", LMeshStats);
	}
};

} // namespace
} // namespace GroundMesh

KT1_REGISTER_SYSTEM(Ground, 1150, GroundMesh::GroundRule)   // DESIGN: run order, after Terrain (1100): a read-only draw table

} // namespace KT1
