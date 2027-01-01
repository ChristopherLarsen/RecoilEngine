/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UNITDRAW D06b, engine-free: the texture types that take our unit shading and their normal maps. Run:
// python -I tools/engine/core_tests.py --tree rc-<yours> --only UNITMAT-

#include "../KT1Test.h"

#include "Game/KT1/Core/UnitMaterial/ArtTable.h"
#include "Game/KT1/Core/UnitMaterial/BuildLayer.h"
#include "Game/KT1/Core/UnitMaterial/MuzzleScale.h"

#include <cmath>
#include <map>
#include <string>
#include <vector>

using namespace KT1::Core::UnitMaterial;

namespace {

ArtDef Def(int id, int type, bool art, const char* artModel, const char* path) { return {id, type, art, artModel, path}; }

} // namespace

KT1_CASE("UNITMAT-COMMANDER-SCALE", "only the four base Commander models get visual scale factors") {
	KT1_CHECK(CommanderScale("t0_land_cmd_a") == 0.80f);
	KT1_CHECK(CommanderScale("t0_land_cmd_x") == 1.95f);
	KT1_CHECK(CommanderScale("t0_land_cmd_y") == 0.73f);
	KT1_CHECK(CommanderScale("t0_land_cmd_z") == 0.90f);
	KT1_CHECK(CommanderScale("t3_land_deputy_a") == 1.0f);
	KT1_CHECK(CommanderScale("") == 1.0f);
}

KT1_CASE("UNITMAT-MUZZLE-SCALE", "a Commander's muzzle point follows its drawn size, others stay") {
	using Params = std::map<std::string, std::string>;
	KT1_CHECK(MuzzleScale(Params{{"art_model", "t0_land_cmd_x"}}) == 1.95f);
	KT1_CHECK(MuzzleScale(Params{{"art_model", "t3_land_deputy_a"}}) == 1.0f);
	KT1_CHECK(MuzzleScale(Params{}) == 1.0f);
}

KT1_CASE("UNITMAT-DRAWN-POINT", "bug 25: a commander's build beam starts within 1 elmo of its build piece as drawn, whichever way it faces") {
	struct P { float x, y, z; };
	struct Row { const char* model; P piece; };
	// the build pieces' rest places in the four models
	constexpr Row rows[] = {{"t0_land_cmd_a", {2.35f, 15.95f, 2.02f}}, {"t0_land_cmd_x", {0.2f, 8.33f, 0.53f}},
		{"t0_land_cmd_y", {0.36f, 14.98f, 6.03f}}, {"t0_land_cmd_z", {0.0f, 10.68f, 5.34f}}};
	constexpr P place{100.0f, 50.0f, 200.0f}, up{0.0f, 1.0f, 0.0f};
	const auto gap = [](const P& a, const P& b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); };
	for (const Row& row : rows) {
		const float scale = CommanderScale(row.model);
		for (int i = 0; i < 8; ++i) {
			const float turn = static_cast<float>(i) * 0.785398f, s = std::sin(turn), c = std::cos(turn);
			// as the model pass draws it: the posed point sized, then turned, then placed
			const P sized{row.piece.x * scale, row.piece.y * scale, row.piece.z * scale};
			const P seen{place.x + sized.x * c + sized.z * s, place.y + sized.y, place.z - sized.x * s + sized.z * c};
			const P right{c, 0.0f, -s}, ahead{s, 0.0f, c};
			KT1_CHECK(gap(DrawnPoint(place, right, up, ahead, row.piece, scale), seen) < 0.01f);
			KT1_CHECK(gap(DrawnPoint(place, right, up, ahead, row.piece, 1.0f), seen) > 1.0f);   // the bug: the size left out
		}
	}
}

KT1_CASE("UNITMAT-BUILD-LAYER", "20-059: progress is measured from the model's own foundation even with an offset pivot") {
	const auto layer = ConstructionLayer(0.25f, -4.0f, 32.0f);
	KT1_CHECK(layer.remaining == 0.75f && (4.0f - layer.base) * layer.inverseHeight == 0.25f);
	KT1_CHECK(ConstructionLayer(-1.0f, 0.0f, 8.0f).remaining == 1.0f);
	KT1_CHECK(ConstructionLayer(1.0f, -4.0f, 32.0f).remaining == 0.0f);
	KT1_CHECK(ConstructionLayer(0.5f, 0.0f, 0.0f).inverseHeight == 0.0f);
}

KT1_CASE("UNITMAT-ART-PATH", "the normal map is named from art_model, else the model path without its folder and suffix") {
	KT1_CHECK(NormalMapPath("t1_tank", "final/other.s3o") == "unittextures/t1_tank_normal.dds");
	KT1_CHECK(NormalMapPath("", "objects3d/final/t1_tank.s3o") == "unittextures/final/t1_tank_normal.dds");
	KT1_CHECK(NormalMapPath("", "final/t1_tank.s3o") == "unittextures/final/t1_tank_normal.dds");
	KT1_CHECK(NormalMapPath("", "name_only") == "unittextures/name_only_normal.dds");
	KT1_CHECK(NormalMapPath("", "x.S3O") == "unittextures/x.S3O_normal.dds");   // the gadget's pattern is case-sensitive
	KT1_CHECK(NormalMapPath("", "a/objects3d/b.s3o") == "unittextures/a/objects3d/b_normal.dds");
}

KT1_CASE("UNITMAT-ART-TABLE", "only types with our shading are listed, ascending, whatever order the definitions come in") {
	std::vector<ArtDef> defs = {Def(4, 9, true, "b", "b.s3o"), Def(1, 7, false, "", "p.s3o"), Def(3, 2, true, "a", "a.s3o"),
		Def(2, 9, true, "b", "b2.s3o")};
	for (int turn = 0; turn < 2; turn++) {
		const std::vector<ArtType> t = BuildArtTable(defs);
		KT1_CHECK(t.size() == 2);
		KT1_CHECK(t[0].textureType == 2 && t[0].defId == 3 && t[0].normalMap == "unittextures/a_normal.dds");
		KT1_CHECK(t[1].textureType == 9 && t[1].defId == 2 && t[1].normalMap == "unittextures/b_normal.dds");
		KT1_CHECK(t[0].fault == ArtFault::None && t[1].fault == ArtFault::None && t[1].faultDefId == 0);
		defs = {defs[3], defs[2], defs[1], defs[0]};
	}
	KT1_CHECK(BuildArtTable({}).empty());
}

KT1_CASE("UNITMAT-ART-FAULT", "a type mixing both kinds, or naming two normal maps, is reported with the definition") {
	const std::vector<ArtType> mixed = BuildArtTable({Def(5, 1, true, "a", ""), Def(2, 1, false, "", "p.s3o")});
	KT1_CHECK(mixed.size() == 1 && mixed[0].fault == ArtFault::Mixed && mixed[0].faultDefId == 2 && mixed[0].defId == 5);
	const std::vector<ArtType> two = BuildArtTable({Def(3, 4, true, "a", ""), Def(8, 4, true, "c", ""), Def(9, 4, false, "", "")});
	KT1_CHECK(two.size() == 1 && two[0].fault == ArtFault::TwoNormals && two[0].faultDefId == 8);
	KT1_CHECK(two[0].normalMap == "unittextures/a_normal.dds");
}
