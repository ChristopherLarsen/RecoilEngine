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

		// The same, down to the lowest ground under the sweep only, not of the whole map. `lowestIn(x0, z0, x1, z1)` gives a height
		// no higher than any ground in that box. The shadow has met the ground by the end of a pass, so the
		// next pass only has to look at the ground up to there.
		template<typename LowestIn>
		float LengthOver(float x, float y, float z, float radius, LowestIn&& lowestIn) const {
			constexpr int PASSES = 2;         // DESIGN: a third pass hardly shortens it
			float length = Length(y, radius);
			for (int i = 0; i < PASSES && length > 0.0f; ++i) {
				const float ex = x + dir[0] * length, ez = z + dir[2] * length;
				ShadowSweep local = *this;
				local.lowest = std::max(lowest, lowestIn(std::min(x, ex) - radius, std::min(z, ez) - radius, std::max(x, ex) + radius, std::max(z, ez) + radius));
				length = std::min(length, local.Length(y, radius));
			}
			return length;
		}

		// `planes`: anything that can be indexed twice: x, y, z of a unit normal that points into the view, then the offset
		template<typename Planes>
		bool Reaches(const Planes& planes, int count, float x, float y, float z, float radius) const {
			return Reaches(planes, count, x, y, z, radius, Length(y, radius));
		}

		template<typename Planes>
		bool Reaches(const Planes& planes, int count, float x, float y, float z, float radius, float length) const {
			enum { X, Y, Z, OFFSET };         // a plane's parts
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
