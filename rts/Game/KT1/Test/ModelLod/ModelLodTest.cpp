/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
// KT1 ModelLod core cases (shlod-lod-meshes): the mesh pick against the original's LODCutoff chains and the list parse.

#include "Game/KT1/Core/ModelLod/ModelLod.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::ModelLod;
}

KT1_CASE("LOD-PICK", "a 100/215 chain: mesh 0 below 100, mesh 1 from 100, still mesh 1 past 215 (the cutoff hides it)") {
	const float c[] = {100.0f, 215.0f};
	KT1_CHECK(Pick(0.0f, c, 2) == 0);
	KT1_CHECK(Pick(99.9f, c, 2) == 0);
	KT1_CHECK(Pick(100.0f, c, 2) == 1);
	KT1_CHECK(Pick(214.0f, c, 2) == 1);
	KT1_CHECK(Pick(900.0f, c, 2) == 1);
	KT1_CHECK(Pick(500.0f, nullptr, 0) == 0);
	const float one[] = {215.0f};
	KT1_CHECK(Pick(300.0f, one, 1) == 0);
	const float three[] = {120.0f, 300.0f, 600.0f};
	KT1_CHECK(Pick(301.0f, three, 3) == 2);
}

KT1_CASE("LOD-PARSE", "lod_models and lod_cutoffs lists; a bad or unordered cutoff list is refused whole") {
	KT1_CHECK(SplitList("a.s3o|b.s3o").size() == 2 && SplitList("a.s3o|b.s3o")[1] == "b.s3o");
	KT1_CHECK(SplitList("").empty() && SplitList("|x|").size() == 1);
	const auto c = ParseCutoffs("100|215");
	KT1_CHECK(c.size() == 2 && c[0] == 100.0f && c[1] == 215.0f);
	KT1_CHECK(ParseCutoffs("215|100").empty());
	KT1_CHECK(ParseCutoffs("100|x").empty());
	KT1_CHECK(ParseCutoffs("0|100").empty());
}
