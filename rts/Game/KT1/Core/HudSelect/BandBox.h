/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// DS-000173 (parity: FAF SelectionDragger tests each unit's selection box against the solid the drag rectangle sweeps out):
// a unit is in the drag box unless its box lies wholly outside one of the solid's planes. No engine include.

#pragma once

#include <array>
#include <cmath>

namespace KT1::Core::HudSelect {

using Vec = std::array<float, 3>;
inline float Dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline Vec Cross(const Vec& a, const Vec& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }

// the unit's box: its middle, its three unit axes and the half length along each
struct UnitBox {
	Vec middle{};
	std::array<Vec, 3> axes{};
	Vec half{};
};

class BandSolid {
public:
	// corners: the rays through the rectangle's corners, in order around it; ahead: the camera's direction
	BandSolid(const Vec& eye, const std::array<Vec, 4>& corners, const Vec& ahead, float reach): eye(eye), ahead(ahead), reach(reach) {
		Vec middle{};
		for (const auto& ray: corners) for (size_t k = 0; k < middle.size(); ++k) middle[k] += ray[k];
		for (size_t i = 0; i < corners.size(); ++i) {
			sides[i] = Cross(corners[i], corners[(i + 1) % corners.size()]);
			if (Dot(sides[i], middle) < 0.0f) for (float& v: sides[i]) v = -v;   // inward
		}
	}
	bool Takes(const UnitBox& box) const {
		const Vec to{box.middle[0] - eye[0], box.middle[1] - eye[1], box.middle[2] - eye[2]};
		for (const auto& side: sides) if (Dot(side, to) + Extent(side, box) < 0.0f) return false;
		const float depth = Dot(ahead, to), extent = Extent(ahead, box);
		return depth + extent >= 0.0f && depth - extent <= reach;
	}

private:
	static float Extent(const Vec& normal, const UnitBox& box) {
		float sum = 0.0f;
		for (size_t k = 0; k < box.axes.size(); ++k) sum += box.half[k] * std::abs(Dot(normal, box.axes[k]));
		return sum;
	}
	Vec eye, ahead;
	float reach;
	std::array<Vec, 4> sides{};
};

} // namespace KT1::Core::HudSelect
