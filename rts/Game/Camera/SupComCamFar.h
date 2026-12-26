/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

/* SupCom (CAM-001 R5): the player camera's far plane reaches at least this far (elmos), so the KardashevCamera's furthest view is never clipped
 * by the stock map-extent estimate (Test Flat: 5232 against a 5790 dMax). Set by CKardashevCamera::Refit to dMax x FAR_FACTOR; 0 = stock. Draw only. */
#ifndef SUPCOM_CAM_FAR_H
#define SUPCOM_CAM_FAR_H

namespace SupComCamFar {
	inline constexpr float FAR_FACTOR = 1.3f;
	inline float minFar = 0.0f;
	// bug 36 (owner 2026-12-26: the closest view cut into the ground and a commander): the player camera's near plane is at
	// most this far (elmos); 0 = stock. Held at minFar the stock near plane (far x 0.001) stood 7 to 20 elmos ahead of an eye
	// 8 above the ground. Set each frame by CKardashevCamera::Update to 1% of the eye's distance to its focus (PARITY: faf-re
	// CameraImpl.cpp UpdateCoords, near clip max(eye distance x 0.01, 0.01)). Draw only.
	inline float maxNear = 0.0f;
}

#endif
