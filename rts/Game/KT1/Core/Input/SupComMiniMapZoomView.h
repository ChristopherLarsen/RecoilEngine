/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef SUPCOM_MINIMAP_ZOOM_VIEW_H
#define SUPCOM_MINIMAP_ZOOM_VIEW_H

#include <algorithm>

// supcom: the region SupComMiniMapZoom shows, in world units. No engine include, so a native test can run it.
struct SupComMiniMapZoomView {
	float centreX = 0.0f;
	float centreZ = 0.0f;
	float zoom = 1.0f; // 1: the whole map

	bool Zoomed() const { return (zoom > 1.0001f); }

	void Set(float x, float z, float zm, float mapX, float mapZ)
	{
		zoom = std::clamp(zm, 1.0f, 4.0f);

		// the region stays on the map
		const float hx = mapX * 0.5f / zoom;
		const float hz = mapZ * 0.5f / zoom;
		centreX = std::clamp(x, hx, mapX - hx);
		centreZ = std::clamp(z, hz, mapZ - hz);
	}

	// DS-000186: a new match shows its whole map, whatever region of the last map was shown
	void Reset() { *this = {}; }

	float CentreX(float mapX) const { return (Zoomed()? centreX: mapX * 0.5f); }
	float CentreZ(float mapZ) const { return (Zoomed()? centreZ: mapZ * 0.5f); }
};

#endif
