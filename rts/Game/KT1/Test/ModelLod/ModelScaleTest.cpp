/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
#include "Game/KT1/Core/ModelLod/ModelScale.h"
#include "Game/KT1/Test/KT1Test.h"

KT1_CASE("MODEL-SCALE-ROW", "a model, its far meshes and any spelling of its path name one row; a piece of a name does not") {
	using namespace KT1::Core::ModelScale;
	KT1_CHECK(RowOf("objects3d/final/t1_mex_y.s3o") == "t1_mex_y");
	KT1_CHECK(RowOf("final/T1_Mex_Y_lod2.s3o") == "t1_mex_y");
	KT1_CHECK(RowOf("t1_mex_y_lod12") == "t1_mex_y");
	KT1_CHECK(RowOf("a\\b\\x_lod.s3o") == "x_lod");
	KT1_CHECK(RowOf("x_lod1b.s3o") == "x_lod1b");
	KT1_CHECK(RowOf("").empty());
	KT1_CHECK(Valid(1.0f) && Valid(0.34f) && !Valid(0.0f) && !Valid(-1.0f) && !Valid(50.0f));
	KT1_CHECK(ValidSeat(0.0f) && ValidSeat(1.48f) && !ValidSeat(-0.1f) && !ValidSeat(50.0f));
}
