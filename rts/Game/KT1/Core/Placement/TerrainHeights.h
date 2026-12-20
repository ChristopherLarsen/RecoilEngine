/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#ifndef KT1_CORE_PLACEMENT_TERRAIN_HEIGHTS_H
#define KT1_CORE_PLACEMENT_TERRAIN_HEIGHTS_H

#include <algorithm>
#include <cmath>

namespace KT1::Core::Placement {

// A height edit addresses inclusive vertices. One vertex still touches the cells on either side.
inline bool HeightUpdateRange(int& lo, int& hi, int limit) {
	if (limit < 1 || hi < lo || lo > limit || hi < 0) return false;
	lo = std::max(lo, 0);
	hi = std::min(hi, limit);
	if (lo == hi) {
		lo = std::max(lo - 1, 0);
		hi = std::min(hi + 1, limit);
	}
	return true;
}

// DS-000046: the original levels a structure skirt with no map-deformability gate. Only the stock
// per-step terraform job of a non-skirt structure still needs a deformable map.
inline bool SiteLevels(bool levelGround, bool fineSkirt, bool mapDamageDisabled) {
	return levelGround && (fineSkirt || !mapDamageDisabled);
}

struct Foundation {
	int x0, z0, x1, z1;
	// Placement widths and centre are in world units. Snap the two ends independently, then clip.
	static Foundation Skirt(float x, float z, float width, float depth, bool turn, float step, int nx, int nz) {
		if (turn) std::swap(width, depth);
		const auto axis = [step](float v, int n) { return std::clamp(v / step, 0.0f, static_cast<float>(n)); };
		return {
			static_cast<int>(std::floor(axis(x - width * 0.5f, nx))), static_cast<int>(std::floor(axis(z - depth * 0.5f, nz))),
			static_cast<int>(std::ceil(axis(x + width * 0.5f, nx))), static_cast<int>(std::ceil(axis(z + depth * 0.5f, nz)))
		};
	}

	// 05-030: read all four corners before changing any height. Return false on an unchanged site.
	template<typename Read, typename Write>
	bool Level(bool horizontal, Read read, Write write) const {
		if (x0 >= x1 || z0 >= z1) return false;
		const float a = read(x0, z0), b = read(x1, z0), c = read(x0, z1), d = read(x1, z1);
		const float mean = (a + b + c + d) * 0.25f;
		// Keep authored vertices exact at both ends and use the same arithmetic on each sync platform.
		const auto interpolate = [](float start, float end, float fraction) {
			return fraction == 1.0f ? end : start + (end - start) * fraction;
		};
		bool changed = false;
		for (int z = z0; z <= z1; ++z) {
			const float t = static_cast<float>(z - z0) / static_cast<float>(z1 - z0);
			const float left = interpolate(a, c, t), right = interpolate(b, d, t);
			for (int x = x0; x <= x1; ++x) {
				const float u = static_cast<float>(x - x0) / static_cast<float>(x1 - x0);
				const float h = horizontal ? mean : interpolate(left, right, u);
				if (h == read(x, z)) continue;
				write(x, z, h);
				changed = true;
			}
		}
		return changed;
	}
};

} // namespace KT1::Core::Placement

#endif
