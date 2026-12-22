/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
// KT1 MeshDissolve core cases (port row 20-037): the fade over the band below the cutoff and the 0.2 skip.

#include <cmath>

#include "Game/KT1/Core/MeshDissolve/CutoffTable.h"
#include "Game/KT1/Core/MeshDissolve/MeshDissolve.h"
#include "Game/KT1/Core/ModelLod/ModelLod.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::MeshDissolve;
bool Near(float a, float b) { return std::fabs(a - b) < 1e-5f; }
bool Close(float a, float b) { return std::fabs(a - b) < 0.01f; }   // widths in map units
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

KT1_CASE("DISSOLVE-CUTOFF-TABLE", "the size rule's table wins while its switch is on; a unit it does not list keeps its own value") {
	CutoffTable t;
	const char* text = R"({"units": [{"unit": "A", "gone_at": 245.2}, {"unit": "B", "gone_at": 460.9}]})";
	KT1_CHECK(KT1::Data::ParseInto(text, KT1::Data::Strictness::Dev, t).accepted);
	KT1_CHECK(Close(t.GoneAt("A"), 245.2f) && Close(t.GoneAt("B"), 460.9f) && t.GoneAt("C") == 0.0f);
	KT1_CHECK(Close(PickCutoff(true, t.GoneAt("A"), 235.0f, 300.0f), 245.2f));
	KT1_CHECK(Close(PickCutoff(false, t.GoneAt("A"), 235.0f, 300.0f), 235.0f));
	KT1_CHECK(Close(PickCutoff(true, t.GoneAt("C"), 235.0f, 300.0f), 235.0f));
	KT1_CHECK(Close(PickCutoff(true, CutoffTable{}.GoneAt("A"), 0.0f, 300.0f), 300.0f));   // no file, no value: by size
}

KT1_CASE("DISSOLVE-UNIT-DEPTH", "shlod-per-unit-depth: a unit's measure is the view width at its own depth, map units") {
	const float eye[3] = {0, 800, 0}, down[3] = {0, -1, 0};
	const WidthRow row = WidthRowOf(eye, down, 0.6f);   // 1.2 wide per unit of depth
	const float nearW = WidthAt(row, 50, 400, 0), farW = WidthAt(row, 0, 0, 0);
	KT1_CHECK(Close(nearW, 60.0f));    // 400 elmos deep = 50 map units
	KT1_CHECK(Close(farW, 120.0f));
	KT1_CHECK(Close(WidthAt(row, 3000, 0, -900), 120.0f));   // depth along the view, not distance from the eye
	KT1_CHECK_EQ(WidthAt(row, 0, 900, 0), 0.0f);             // behind the eye
	// a near unit keeps its model while a far one in the same view is gone
	KT1_CHECK_EQ(Alpha(nearW, 100.0f), 1.0f);
	KT1_CHECK_EQ(Alpha(farW, 100.0f), 0.0f);
}

KT1_CASE("DISSOLVE-UNIT-DEPTH-TILT", "a tilted camera far from the map origin: near and far ground, wide and narrow fov") {
	const float eye[3] = {8000, 1200, 6000}, dir[3] = {0, -0.6f, 0.8f};
	const WidthRow narrow = WidthRowOf(eye, dir, 0.5f), wide = WidthRowOf(eye, dir, 0.75f);
	// the ground point on the view axis is 2000 elmos out, 250 map units
	KT1_CHECK(Close(WidthAt(narrow, 8000, 0, 7600), 250.0f));
	KT1_CHECK(Close(WidthAt(wide, 8000, 0, 7600), 375.0f));
	// 1000 elmos further along the ground adds 800 of depth
	KT1_CHECK(Close(WidthAt(narrow, 8000, 0, 8600), 350.0f));
	KT1_CHECK(Close(WidthAt(narrow, 9500, 0, 8600), 350.0f));   // sideways does not count
}

KT1_CASE("DISSOLVE-UNIT-DEPTH-LOD", "in one view each unit takes the LOD mesh of its own depth") {
	const float eye[3] = {0, 1600, 0}, down[3] = {0, -1, 0};
	const WidthRow row = WidthRowOf(eye, down, 0.6f);
	const float cutoffs[2] = {100.0f, 215.0f};
	const float highW = WidthAt(row, 0, 1000, 0), lowW = WidthAt(row, 0, 0, 0);   // 90 and 240
	KT1_CHECK_EQ(KT1::Core::ModelLod::Pick(highW, cutoffs, 2), 0);
	KT1_CHECK_EQ(KT1::Core::ModelLod::Pick(lowW, cutoffs, 2), 1);
	KT1_CHECK_EQ(Alpha(highW, cutoffs[1] + BAND), 1.0f);
	KT1_CHECK_EQ(Alpha(lowW, cutoffs[1] + BAND), 0.0f);
}
