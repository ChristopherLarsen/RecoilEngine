/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
// KT1 Core: the model dissolve near its cutoff (port row 20-037), engine-free. Our own code after the original's rule:
// a model fades out over a band of view width ending at its cutoff, and an instance faded below a floor is not drawn.
#pragma once

namespace KT1::Core::MeshDissolve {
	constexpr float BAND = 20.0f;        // PARITY: ren_MeshDissolve, map units of view width (original Mesh.cpp default)
	constexpr float SKIP_BELOW = 0.2f;   // PARITY: ren_MeshDissolveCutoff, an instance this faded is skipped

	// width: the view's zoom width; cutoff: where the model is gone (the unit's last LOD cutoff plus BAND).
	// 1 fully drawn .. 0 not drawn.
	inline float Alpha(float width, float cutoff, float band = BAND, float skipBelow = SKIP_BELOW) {
		if (width > cutoff) return 0.0f;
		if (band <= 0.0f) return 1.0f;
		const float a = (cutoff - width) / band;
		if (a >= 1.0f) return 1.0f;
		return (a < skipBelow) ? 0.0f : a;
	}
}
