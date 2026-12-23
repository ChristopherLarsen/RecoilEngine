/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UNITDRAW D06b, engine-free: the texture types that take our unit shading and their normal maps. Run:
// python -I tools/engine/core_tests.py --tree rc-<yours> --only UNITMAT-

#include "../KT1Test.h"

#include "Game/KT1/Core/UnitMaterial/ArtTable.h"
#include "Game/KT1/Core/UnitMaterial/BuildLayer.h"
#include "Game/KT1/Core/UnitMaterial/MuzzleScale.h"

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
	float y = 8.0f;
	ScaleMuzzle(Params{{"art_model", "t0_land_cmd_x"}}, y);
	KT1_CHECK(y == 8.0f * 1.95f);
	y = 8.0f;
	ScaleMuzzle(Params{{"art_model", "t3_land_deputy_a"}}, y);
	KT1_CHECK(y == 8.0f);
	ScaleMuzzle(Params{}, y);
	KT1_CHECK(y == 8.0f);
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
