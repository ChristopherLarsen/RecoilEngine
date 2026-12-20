/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
// KT1 MeshDissolve core cases (port row 20-037): the fade over the band below the cutoff and the 0.2 skip.

#include <cmath>

#include "Game/KT1/Core/MeshDissolve/MeshDissolve.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::MeshDissolve;
bool Near(float a, float b) { return std::fabs(a - b) < 1e-5f; }
}

KT1_CASE("DISSOLVE-BAND", "a model at cutoff 235 is whole to 215, fades over the 20 band, gone past 235") {
	KT1_CHECK(Near(Alpha(100.0f, 235.0f), 1.0f));
	KT1_CHECK(Near(Alpha(215.0f, 235.0f), 1.0f));
	KT1_CHECK(Near(Alpha(225.0f, 235.0f), 0.5f));
	KT1_CHECK(Near(Alpha(230.0f, 235.0f), 0.25f));
	KT1_CHECK(Alpha(236.0f, 235.0f) == 0.0f);
}

KT1_CASE("DISSOLVE-SKIP", "below ren_MeshDissolveCutoff 0.2 the instance is not drawn") {
	KT1_CHECK(Near(Alpha(231.0f, 235.0f), 0.2f));
	KT1_CHECK(Alpha(231.5f, 235.0f) == 0.0f);
	KT1_CHECK(Alpha(234.0f, 235.0f) == 0.0f);
}

KT1_CASE("DISSOLVE-OFF", "a zero band pops at the cutoff; the parity constants") {
	KT1_CHECK(Alpha(234.9f, 235.0f, 0.0f, SKIP_BELOW) == 1.0f);
	KT1_CHECK(Alpha(235.0f, 235.0f, 0.0f) == 1.0f && Alpha(235.0f, 235.0f, BAND) == 0.0f);
	KT1_CHECK(Alpha(235.1f, 235.0f, 0.0f, SKIP_BELOW) == 0.0f);
	KT1_CHECK(BAND == 20.0f && SKIP_BELOW == 0.2f);
}

KT1_CASE("DISSOLVE-CUTOFF-BY-SIZE", "bots go first, factories later, experimentals last (bug-model-icon-zoom)") {
	KT1_CHECK(Near(CutoffForSize(1.0f), 235.0f));     // small bot: the original's 215 + band
	KT1_CHECK(Near(CutoffForSize(4.0f), 320.0f));
	KT1_CHECK(std::fabs(CutoffForSize(8.0f) - (520.0f + 100.0f * 1.5f / 3.5f)) < 1e-3f);  // T1 factory
	KT1_CHECK(Near(CutoffForSize(30.0f), 1020.0f));   // experimental cap
	float last = 0.0f;
	for (float s = 0.0f; s < 20.0f; s += 0.5f) { KT1_CHECK(CutoffForSize(s) >= last); last = CutoffForSize(s); }
	KT1_CHECK(CutoffForSize(8.0f) > CutoffForSize(1.0f) + 250.0f);  // a factory outlives a bot by far
}

KT1_CASE("DISSOLVE-UNIT-DEPTH", "shlod-per-unit-depth: each unit's cut-off width is its own camera depth in map units") {
	const float eye[3] = {0, 800, 0}, down[3] = {0, -1, 0};
	const float near_[3] = {50, 400, 0}, far_[3] = {0, 0, 0}, behind[3] = {0, 900, 0};
	KT1_CHECK_EQ(DepthWidth(eye, down, near_), 50.0f);
	KT1_CHECK_EQ(DepthWidth(eye, down, far_), 100.0f);
	KT1_CHECK_EQ(DepthWidth(eye, down, behind), 0.0f);
	// a near unit keeps its model while a far one at the same view is gone
	KT1_CHECK(Alpha(DepthWidth(eye, down, near_), 60.0f) > 0.0f);
	KT1_CHECK_EQ(Alpha(DepthWidth(eye, down, far_), 60.0f), 0.0f);
}
