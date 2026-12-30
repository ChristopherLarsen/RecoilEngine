/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw host, engine-free: where in the picture water can be seen. The map is cut into cells; a cell is wet when some of
// its ground lies under the highest wave. What the water pass copies and draws is then only needed inside the rectangle
// around the wet cells, and not at all when none is in the picture. When in doubt it answers with more, never with less.

#ifndef KT1_CORE_DRAWHOST_WATER_WINDOW_H
#define KT1_CORE_DRAWHOST_WATER_WINDOW_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace KT1::Core::DrawHost {

struct WaterWindow {
	bool any = false;
	int x0 = 0, y0 = 0, x1 = 0, y1 = 0;   // pixels from the view's lower left corner, the end is not in it

	int Width() const { return x1 - x0; }
	int Height() const { return y1 - y0; }
	bool operator==(const WaterWindow&) const = default;

	WaterWindow Grown(int by, int width, int height) const {
		if (!any) return *this;
		return {true, std::max(x0 - by, 0), std::max(y0 - by, 0), std::min(x1 + by, width), std::min(y1 + by, height)};
	}
};

class WaterCells {
public:
	static constexpr int CELL = 32;            // DESIGN: height squares a side of one cell
	static constexpr float WAVE = 3.0f;        // DESIGN: the water plane moves up and down by this much (BumpWaterVS.glsl)
	static constexpr float SHORE = 5.0f;       // DESIGN: elmos more, for ground drawn a little lower than it is

	bool Empty() const { return wet.empty(); }
	void Clear() { wet.clear(); }
	bool Wet(int x, int z) const { return wet[z * nx + x] != 0; }
	int CellsX() const { return nx; }
	int CellsZ() const { return nz; }

	// heights: (squaresX + 1) by (squaresZ + 1) corners, rows along x
	void Build(const float* heights, int squaresX, int squaresZ) {
		mx = squaresX;
		mz = squaresZ;
		nx = (mx + CELL - 1) / CELL;
		nz = (mz + CELL - 1) / CELL;
		wet.assign(static_cast<size_t>(nx) * nz, 0);
		Update(heights, 0, 0, mx, mz);
	}

	// the corners x0..x1, z0..z1 (both ends in it) changed
	void Update(const float* heights, int x0, int z0, int x1, int z1) {
		// a corner on the line between two cells belongs to both
		const int cx0 = std::clamp((x0 - 1) / CELL, 0, nx - 1), cx1 = std::clamp(x1 / CELL, 0, nx - 1);
		const int cz0 = std::clamp((z0 - 1) / CELL, 0, nz - 1), cz1 = std::clamp(z1 / CELL, 0, nz - 1);
		for (int cz = cz0; cz <= cz1; ++cz)
			for (int cx = cx0; cx <= cx1; ++cx)
				wet[cz * nx + cx] = Lowest(heights, cx, cz) < WAVE + SHORE;
	}

	// viewProjection: column by column, as OpenGL has it; square: elmos a side of a height square
	WaterWindow Window(const float* viewProjection, int width, int height, float square) const {
		float lo[2] = {1.0f, 1.0f}, hi[2] = {-1.0f, -1.0f};
		bool any = false;
		for (int cz = 0; cz < nz; ++cz) {
			for (int cx = 0; cx < nx; ++cx) {
				if (!Wet(cx, cz)) continue;
				int last = cx;
				while (last + 1 < nx && Wet(last + 1, cz)) ++last;   // a run of wet cells is one box
				const int seen = Box(viewProjection, cx * CELL * square, std::min((last + 1) * CELL, mx) * square,
					cz * CELL * square, std::min((cz + 1) * CELL, mz) * square, lo, hi);
				if (seen == EVERYWHERE) return {true, 0, 0, width, height};
				any |= (seen == PART);
				cx = last;
			}
		}
		if (!any) return {};
		// two pixels more on each side: the edge of a pixel, and the rounding here
		constexpr int EDGE = 2;   // DESIGN: pixels
		const auto pixel = [](float ndc, int size) { return (ndc + 1.0f) * 0.5f * static_cast<float>(size); };
		const WaterWindow w = {true, static_cast<int>(std::floor(pixel(lo[0], width))), static_cast<int>(std::floor(pixel(lo[1], height))),
			static_cast<int>(std::ceil(pixel(hi[0], width))), static_cast<int>(std::ceil(pixel(hi[1], height)))};
		return w.Grown(EDGE, width, height);
	}

private:
	enum Seen { NOWHERE, PART, EVERYWHERE };

	float Lowest(const float* heights, int cx, int cz) const {
		float low = heights[(cz * CELL) * (mx + 1) + cx * CELL];
		for (int z = cz * CELL; z <= std::min((cz + 1) * CELL, mz); ++z)
			for (int x = cx * CELL; x <= std::min((cx + 1) * CELL, mx); ++x)
				low = std::min(low, heights[z * (mx + 1) + x]);
		return low;
	}

	static Seen Box(const float* m, float x0, float x1, float z0, float z1, float (&lo)[2], float (&hi)[2]) {
		constexpr float NEAR_W = 1.0f;   // DESIGN: a corner closer to the camera than this has no safe place in the picture
		float p[8][3];
		unsigned out = 0xF;
		bool behind = false;
		for (int i = 0; i < 8; ++i) {
			const float x = (i & 1) ? x1 : x0, y = (i & 2) ? WAVE : -WAVE, z = (i & 4) ? z1 : z0;
			const float cx = m[0] * x + m[4] * y + m[8] * z + m[12];
			const float cy = m[1] * x + m[5] * y + m[9] * z + m[13];
			const float cw = m[3] * x + m[7] * y + m[11] * z + m[15];
			out &= (cx < -cw ? 1u : 0u) | (cx > cw ? 2u : 0u) | (cy < -cw ? 4u : 0u) | (cy > cw ? 8u : 0u);
			behind |= (cw < NEAR_W);
			p[i][0] = cx;
			p[i][1] = cy;
			p[i][2] = cw;
		}
		if (out != 0) return NOWHERE;   // all of it past one side of the picture
		if (behind) return EVERYWHERE;
		for (const auto& q : p) {
			for (int a = 0; a < 2; ++a) {
				const float at = std::clamp(q[a] / q[2], -1.0f, 1.0f);
				lo[a] = std::min(lo[a], at);
				hi[a] = std::max(hi[a], at);
			}
		}
		return PART;
	}

	int mx = 0, mz = 0, nx = 0, nz = 0;
	std::vector<uint8_t> wet;
};

} // namespace KT1::Core::DrawHost

#endif
