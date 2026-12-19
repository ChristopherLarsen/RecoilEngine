/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
// KT1 Core: the model dissolve near its cutoff (port row 20-037), engine-free. Our own code after the original's rule:
// a model fades out over a band of view width ending at its cutoff, and an instance faded below a floor is not drawn.
#pragma once

namespace KT1::Core::MeshDissolve {
	constexpr float BAND = 20.0f;        // PARITY: ren_MeshDissolve, map units of view width (original Mesh.cpp default)
	constexpr float SKIP_BELOW = 0.2f;   // PARITY: ren_MeshDissolveCutoff, an instance this faded is skipped

	// PARITY (bug-model-icon-zoom): a model's cutoff by its size, piecewise linear through the medians of the
	// original's last mesh LOD cutoff by blueprint size class (size: the unit's diameter in map units; 1 map unit =
	// 8 elmos). Small bots go first, factories later, experimentals last. Plus BAND: where the model is gone.
	inline float CutoffForSize(float size) {
		static constexpr float S[] = {2.0f, 4.0f, 6.5f, 10.0f, 16.0f};
		static constexpr float C[] = {215.0f, 300.0f, 500.0f, 600.0f, 1000.0f};
		constexpr int N = 5;
		float lod = C[N - 1];
		if (!(size > S[0])) lod = C[0];
		else for (int i = 1; i < N; ++i) if (size <= S[i]) {
			lod = C[i - 1] + (C[i] - C[i - 1]) * (size - S[i - 1]) / (S[i] - S[i - 1]);
			break;
		}
		return lod + BAND;
	}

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
