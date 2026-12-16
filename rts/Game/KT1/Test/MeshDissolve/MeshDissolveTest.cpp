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
