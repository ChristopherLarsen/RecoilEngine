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

// The cells of mip `level` that make up the changed cells of the next one, two by two: calls pair(x, z) with the first cell
// of each group. lo and hi are the changed cells of level 0, hi included. A last cell with an even number has its group too;
// left out, that group kept its old height until the whole map was made anew, so a loaded game had other radar ground.
template<typename Pair>
void ForMipPairs(int loX, int loZ, int hiX, int hiZ, int level, Pair pair) {
	for (int z = (loZ >> level) & ~1; z <= (hiZ >> level); z += 2)
		for (int x = (loX >> level) & ~1; x <= (hiX >> level); x += 2)
			pair(x, z);
}

// DS-000046: the original levels a structure skirt with no map-deformability gate. Only the stock
// per-step terraform job of a non-skirt structure still needs a deformable map.
inline bool SiteLevels(bool levelGround, bool fineSkirt, bool mapDamageDisabled) {
	return levelGround && (fineSkirt || !mapDamageDisabled);
}

struct Foundation {
	int x0, z0, x1, z1;
	// Placement widths and centre are in world units. Snap the two ends independently, then clip.
	// PARITY: a skirt that ends on half squares levels out to the square lines outside it: floor of the low edge, ceil of the high
	// one, both lines included (lua.nx2 lua/sim/units/StructureUnit.lua 324 to 365, lua/sim/Unit.lua 369 to 380,
	// lua/sim/TerrainUtils.lua 55 to 66; faf-re sim/Sim.cpp 23923 to 23940: a rect of size 0 writes its one point)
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

struct SlopeNormal { float x, y, z; };

// PARITY: a structure that levels its skirt (and not to one height) is turned to the ground under it, by the mean slope over its
// footprint; one of a single map unit reads one side of each axis (lua.nx2 lua/sim/units/StructureUnit.lua 112 to 131,
// lua/sim/TerrainUtils.lua GetTerrainSlopeAngles). height(x, z) is the ground; mapUnit is one map unit in world units.
template<typename Height>
SlopeNormal StructureUp(float x, float z, float width, float depth, float mapUnit, Height height) {
	const float y = height(x, z), hw = width * 0.5f, hd = depth * 0.5f;
	const float east = (height(x + hw, z) - y) / hw, north = (height(x, z - hd) - y) / hd;
	const float risingX = width >= 2.0f * mapUnit ? (east - (height(x - hw, z) - y) / hw) * 0.5f : east;
	const float risingZ = depth >= 2.0f * mapUnit ? ((height(x, z + hd) - y) / hd - north) * 0.5f : -north;
	const float inverse = 1.0f / std::sqrt(risingX * risingX + 1.0f + risingZ * risingZ);
	return { -risingX * inverse, inverse, -risingZ * inverse };
}

} // namespace KT1::Core::Placement

#endif
