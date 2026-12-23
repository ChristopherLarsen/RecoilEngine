/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the ground an aircraft flies over. No engine include: tested engine-free (Test/Move/HeightBlocksTest.cpp).
// The original does not follow the ground below a plane but the highest point of the map block it is in. The block's side is
// a power of two near the plane's look-ahead (STIMap::LookAheadForMaxTerrain, STIMap.cpp:3066-3112), so a plane is up before
// it reaches a hill in its block and comes down onto a goal as the way left shrinks.

#ifndef KT1_CORE_AIRMOVE_HEIGHTBLOCKS_H
#define KT1_CORE_AIRMOVE_HEIGHTBLOCKS_H

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <vector>

namespace KT1::Core::AirMove {

// the size step of the block for a look-ahead in map units (one map square each): its side is 2^step squares; 0: the point itself
inline int BlockStep(float lookAhead, int most) {
	if (lookAhead < 1.0f)
		return 0;
	const int step = static_cast<int>(std::bit_width(static_cast<uint32_t>(std::lrint(lookAhead * 0.5f))));
	return std::max(1, std::min(step, most));
}

// the highest corner height of every aligned block of 2, 4, 8 ... squares
class HeightBlocks {
public:
	// squares of the map; the heights are its corners, (w + 1) x (h + 1)
	void Reset(int w, int h) {
		mapX = std::max(w, 0);
		mapZ = std::max(h, 0);
		levels.clear();
		const int side = std::min(mapX, mapZ);
		const int most = (side > 1)? static_cast<int>(std::bit_width(static_cast<uint32_t>(side - 1))): 0;
		for (int l = 1; l <= most; ++l)
			levels.emplace_back(static_cast<size_t>(Count(mapX, l)) * Count(mapZ, l), 0.0f);
	}

	int Most() const { return static_cast<int>(levels.size()); }

	// the corners from (x1, z1) to (x2, z2), inclusive, changed
	void Refresh(const float* corners, int x1, int z1, int x2, int z2) {
		if (levels.empty())
			return;
		x1 = std::clamp(x1 - 1, 0, mapX - 1); x2 = std::clamp(x2, 0, mapX - 1);   // a corner belongs to the squares on both sides
		z1 = std::clamp(z1 - 1, 0, mapZ - 1); z2 = std::clamp(z2, 0, mapZ - 1);
		for (int bz = z1 >> 1; bz <= (z2 >> 1); ++bz) {
			for (int bx = x1 >> 1; bx <= (x2 >> 1); ++bx) {
				float top = corners[(bz * 2) * (mapX + 1) + bx * 2];
				for (int z = bz * 2; z <= std::min(bz * 2 + 2, mapZ); ++z)
					for (int x = bx * 2; x <= std::min(bx * 2 + 2, mapX); ++x)
						top = std::max(top, corners[z * (mapX + 1) + x]);
				levels[0][bz * Count(mapX, 1) + bx] = top;
			}
		}
		for (int l = 2; l <= Most(); ++l) {
			const std::vector<float>& from = levels[l - 2];
			const int fw = Count(mapX, l - 1), fh = Count(mapZ, l - 1);
			for (int bz = z1 >> l; bz <= (z2 >> l); ++bz) {
				for (int bx = x1 >> l; bx <= (x2 >> l); ++bx) {
					float top = from[(bz * 2) * fw + bx * 2];
					for (int z = bz * 2; z <= std::min(bz * 2 + 1, fh - 1); ++z)
						for (int x = bx * 2; x <= std::min(bx * 2 + 1, fw - 1); ++x)
							top = std::max(top, from[z * fw + x]);
					levels[l - 1][bz * Count(mapX, l) + bx] = top;
				}
			}
		}
	}

	// the highest point of the block of 2^step squares that holds this square; step from 1 to Most()
	float Max(int step, int x, int z) const {
		x = std::clamp(x, 0, mapX - 1) >> step;
		z = std::clamp(z, 0, mapZ - 1) >> step;
		return levels[step - 1][static_cast<size_t>(z) * Count(mapX, step) + x];
	}

private:
	static int Count(int squares, int step) { return (squares + (1 << step) - 1) >> step; }

	int mapX = 0, mapZ = 0;
	std::vector<std::vector<float>> levels;
};

// The height a plane measures its own from moves to the block's highest point at the climb rate, and sinks at half of it
// (CUnitMotion.cpp:4038-4044). Any one unit of length; climb is per step.
inline float FollowGround(float now, float block, float climb) {
	const float band = (now > block)? climb * 0.5f: climb;
	return std::max(now - band, std::min(now + band, block));
}

// The share of its speed a plane keeps before ground higher than one second of its climb above it (CUnitMotion.cpp:4025-4035).
// Map units. block: the highest point of the look-ahead's block, half: that of half the look-ahead, both over the water, like y.
// The original takes 1.5 times the second height counted from the bottom of the map, so the height of the water counts.
inline constexpr float WATER_ABOVE_BOTTOM = 20.0f;   // PLACEHOLDER: the original's maps have the water at about 17 to 25
inline constexpr float SLOWEST = 0.2f;
inline float HillSpeedShare(float lookAhead, float block, float half, float y, float climbPerSecond) {
	if (block - y <= climbPerSecond || lookAhead <= 1.0f)
		return 1.0f;
	const float reach = lookAhead * 0.5f;
	const float clearance = std::max((half + WATER_ABOVE_BOTTOM) * 1.5f - WATER_ABOVE_BOTTOM - y, 0.0f);
	const float share = std::max(SLOWEST, (reach - clearance) / reach);
	return share * share;
}

} // namespace KT1::Core::AirMove

#endif
