/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
#include <algorithm>

namespace KT1::Core::DrawHost {
	// Can the shadow of a sphere be seen in a view? The shadow is the sphere swept along the light until it is below the lowest
	// ground. It is out of the view when one plane of the view has the whole sweep behind it. The test can keep a shadow
	// that is not seen, near the view's edges, but it never drops one that is.
	struct ShadowSweep {
		float dir[3] = {0.0f, -1.0f, 0.0f};   // the way the light travels, unit length
		float lowest = 0.0f;                  // the lowest ground
		float farthest = 0.0f;                // the longest sweep, for a light near the horizon

		// how far a sphere with its middle at `y` is swept
		float Length(float y, float radius) const {
			constexpr float LEVEL = 0.001f;   // DESIGN: a light this level, or from below, never gets to the ground
			if (dir[1] > -LEVEL) return farthest;
			return std::clamp((y + radius - lowest) / -dir[1], 0.0f, farthest);
		}

		// `planes`: anything that can be indexed twice: x, y, z of a unit normal that points into the view, then the offset
		template<typename Planes>
		bool Reaches(const Planes& planes, int count, float x, float y, float z, float radius) const {
			enum { X, Y, Z, OFFSET };         // a plane's parts
			const float length = Length(y, radius);
			for (int i = 0; i < count; ++i) {
				const auto& p = planes[i];
				const float at = p[X] * x + p[Y] * y + p[Z] * z + p[OFFSET];
				const float along = p[X] * dir[X] + p[Y] * dir[Y] + p[Z] * dir[Z];
				if (at + std::max(0.0f, along * length) < -radius) return false;
			}
			return true;
		}
	};
}
