/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the ground of one height cell, as the original has it (MOV-008 v3, DS-000231/232). Two surfaces:
// a height query is bilinear between the four corners; a ray meets the two flat triangles split from the top left
// corner to the bottom right one. They agree on the cell's edges, and differ inside a twisted cell by at most a
// quarter of its twist (h00 + h11 - h10 - h01).
//
//   h00 (TL) ______ h10 (TR)   x to the right, z down
//       |\        |
//       |   \  UR |
//       | LL   \  |
//   h01 (BL) ------ h11 (BR)

#ifndef KT1_CORE_PLACEMENT_HEIGHT_CELL_H
#define KT1_CORE_PLACEMENT_HEIGHT_CELL_H

namespace KT1::Core::Placement {

struct HeightCell {
	float h00 = 0.0f, h10 = 0.0f, h01 = 0.0f, h11 = 0.0f;

	// `hs`: the top left corner's place in a corner height map `row` corners wide. The cell must lie on the map.
	static HeightCell At(const float* corners, int hs, int row) {
		return {corners[hs], corners[hs + 1], corners[hs + row], corners[hs + row + 1]};
	}

	// Where a unit stands: fx, fz in 0..1 across the cell.
	float Height(float fx, float fz) const {
		const float left  = h00 + (h01 - h00) * fz;
		const float right = h10 + (h11 - h10) * fz;
		return left + (right - left) * fx;
	}

	// What a ray meets: the triangle's plane at fx, fz (each plane goes on past its own half of the cell).
	float UpperRight(float fx, float fz) const { return h00 + (h10 - h00) * fx + (h11 - h10) * fz; }
	float LowerLeft(float fx, float fz) const { return h00 + (h11 - h01) * fx + (h01 - h00) * fz; }
	float Face(float fx, float fz) const { return (fx >= fz) ? UpperRight(fx, fz) : LowerLeft(fx, fz); }

	struct Point { float fx, y, fz; };   // fx, fz across the cell (outside 0..1 beyond it), y in world height

	// The part of the way from `a` to `b` at which the ray first goes down through a triangle of this cell; -1: none.
	// A ray that starts under a triangle's plane does not enter the ground through it.
	float Hit(const Point& a, const Point& b) const {
		const float ur = Cross(a.y - UpperRight(a.fx, a.fz), b.y - UpperRight(b.fx, b.fz), a, b, true);
		const float ll = Cross(a.y - LowerLeft(a.fx, a.fz), b.y - LowerLeft(b.fx, b.fz), a, b, false);
		if (ur < 0.0f) return ll;
		if (ll < 0.0f) return ur;
		return (ll < ur) ? ll : ur;
	}

private:
	// DESIGN: how far past its edges a triangle still takes a hit, in cells, so that rounding cannot let a ray slip
	// between two of them.
	static constexpr float EDGE = 1e-3f;

	static float Cross(float above, float below, const Point& a, const Point& b, bool upperRight) {
		if (above < 0.0f || below > 0.0f || above == below) return -1.0f;
		const float t = above / (above - below);
		const float fx = a.fx + (b.fx - a.fx) * t;
		const float fz = a.fz + (b.fz - a.fz) * t;
		if (fx < -EDGE || fx > 1.0f + EDGE || fz < -EDGE || fz > 1.0f + EDGE) return -1.0f;
		return ((upperRight ? fz - fx : fx - fz) <= EDGE) ? t : -1.0f;
	}
};

// The part of a ray's way, from height `fromY` to `toY`, that lies above the map's highest ground `top` and can be skipped; -1: all
// of it does, so it meets no ground. As the original (faf-re STIMap.cpp CHeightField::DoIntersection): a tile lower than both
// ends of the way in it is passed over, and nothing beyond the end counts.
inline float SkipAbove(float fromY, float toY, float top) {
	if (fromY <= top) return 0.0f;
	return (toY > top) ? -1.0f : (fromY - top) / (fromY - toY);
}

// A ray that stays in one row or column of cells: `hit(cell)` for each from `first` to `last`, the one it ends in too, as the
// original does. The first result that is not negative, else -1.
template <typename Test>
float FirstHitAlong(int first, int last, Test&& hit) {
	const int step = (last >= first) ? 1 : -1;
	for (int cell = first; ; cell += step) {
		const float at = hit(cell);
		if (at >= 0.0f) return at;
		if (cell == last) return -1.0f;
	}
}

} // namespace KT1::Core::Placement

#endif
