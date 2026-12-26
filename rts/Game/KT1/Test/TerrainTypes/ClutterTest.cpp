/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ground clutter cases (SceneDress): a cell's item, the share of each model, and the files.

#include "Game/KT1/Core/TerrainTypes/Clutter.h"
#include "Game/KT1/Test/KT1Test.h"

namespace CL = KT1::Core::Clutter;

KT1_CASE("TT-CLUTTER-ITEMS", "a cell always gives the same item, inside the cell, and every model turns up") {
	int held = 0, by[CL::MODELS] = {};
	for (int x = 0; x < 100; ++x) {
		for (int z = 0; z < 100; ++z) {
			CL::Item a, b;
			const bool has = CL::ItemOf(x, z, a);
			KT1_CHECK(has == CL::ItemOf(x, z, b));
			if (!has) continue;
			++held;
			KT1_CHECK(a.model >= 0 && a.model < CL::MODELS && a.model == b.model && a.x == b.x && a.turn == b.turn);
			++by[a.model];
			KT1_CHECK(a.x >= x * CL::CELL && a.x <= (x + 1) * CL::CELL && a.z >= z * CL::CELL && a.z <= (z + 1) * CL::CELL);
			KT1_CHECK(a.scale >= 0.75f && a.scale <= 1.25f && a.shade >= 0.85f && a.shade <= 1.151f);
		}
	}
	KT1_CHECK(held > 2300 && held < 2700);   // one cell in four
	for (const int n: by) KT1_CHECK(n > held / 6 && n < held / 3);
}

KT1_CASE("TT-CLUTTER-FILES", "four models, one texture for each map setting, no grass on the moon or by lava") {
	KT1_CHECK(CL::ModelFile(0) == "clutter/tuft_1.s3o" && CL::ModelFile(1) == "clutter/tuft_2.s3o");
	KT1_CHECK(CL::ModelFile(2) == "clutter/pebble_1.s3o" && CL::ModelFile(3) == "clutter/pebble_2.s3o");
	KT1_CHECK(CL::TextureFile("meadow") == "unittextures/ta_meadow_clutter_tex1.dds");
	KT1_CHECK(CL::Grows("meadow") && CL::Grows("tundra") && CL::Grows("dunes") && CL::Grows("badlands")
		&& !CL::Grows("lunar") && !CL::Grows("ember") && !CL::Grows("vesuv"));
}
