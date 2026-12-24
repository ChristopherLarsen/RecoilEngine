/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */


#include "Ground.h"
#include "ReadMap.h"
#include "Game/KT1/Core/Placement/HeightCell.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "System/SpringMath.h"

#include <cassert>
#include <limits>

#include "System/Misc/TracyDefs.h"

#undef far // avoid collision with windef.h
#undef near

using KT1::Core::Placement::FirstHitAlong;
using KT1::Core::Placement::HeightCell;
using KT1::Core::Placement::SkipAbove;

// the height cell under a point and the point's place in it (0..1 across the cell)
static inline HeightCell CornerCell(float x, float z, const float* cornerHeightMap, float& fx, float& fz)
{
	// maxxpos and maxzpos lie short of the last corner, so the cell's four corners are always on the map
	x = std::clamp(x, 0.0f, float3::maxxpos) / SQUARE_SIZE;
	z = std::clamp(z, 0.0f, float3::maxzpos) / SQUARE_SIZE;

	const int ix = x;
	const int iz = z;

	fx = x - ix;
	fz = z - iz;

	return HeightCell::At(cornerHeightMap, ix + iz * mapDims.mapxp1, mapDims.mapxp1);
}

// KT1 MOV-008 v3 (DS-000231): bilinear between the corners, the surface units stand on
static inline float InterpolateCornerHeight(float x, float z, const float* cornerHeightMap)
{
	float fx, fz;
	const HeightCell cell = CornerCell(x, z, cornerHeightMap, fx, fz);
	return cell.Height(fx, fz);
}

// the surface rays meet (DS-000232): two triangles a cell, split from its top left corner to its bottom right one
static inline float FaceHeight(float x, float z, const float* cornerHeightMap)
{
	float fx, fz;
	const HeightCell cell = CornerCell(x, z, cornerHeightMap, fx, fz);
	return cell.Face(fx, fz);
}


static inline float LineGroundSquareCol(
	const float* heightmap,
	const float3& from,
	const float3& to,
	const int xs,
	const int ys
) {
	RECOIL_DETAILED_TRACY_ZONE;
	const bool inMap = (xs >= 0) && (ys >= 0) && (xs <= mapDims.mapxm1) && (ys <= mapDims.mapym1);
//	assert(inMap);
	if (!inMap)
		return -1.0f;

	const HeightCell cell = HeightCell::At(heightmap, ys * mapDims.mapxp1 + xs, mapDims.mapxp1);
	const float alpha = cell.Hit(
		{from.x / SQUARE_SIZE - xs, from.y, from.z / SQUARE_SIZE - ys},
		{  to.x / SQUARE_SIZE - xs,   to.y,   to.z / SQUARE_SIZE - ys}
	);

	return (alpha >= 0.0f) ? mix(from, to, alpha).distance(from) : -2.0f;
}



/*
void CGround::CheckColSquare(CProjectile* p, int x, int y)
{
	if (!(x >= 0 && y >= 0 && x < mapDims.mapx && y < mapDims.mapy))
		return;

	float xp = p->pos.x;
	float yp = p->pos.y;
	float zp = p->pos.z;

	const float* hm = readMap->GetCornerHeightMapSynced();
	const float3* fn = readMap->GetFaceNormalsSynced();
	const int hmIdx = (y * mapDims.mapx + x);
	const float xt = x * SQUARE_SIZE;
	const float& yt0 = hm[ y      * mapDims.mapxp1 + x    ];
	const float& yt1 = hm[(y + 1) * mapDims.mapxp1 + x + 1];
	const float zt = y * SQUARE_SIZE;

	const float3& fn0 = fn[hmIdx * 2    ];
	const float3& fn1 = fn[hmIdx * 2 + 1];
	const float dx0 = (xp -  xt     );
	const float dy0 = (yp -  yt0    );
	const float dz0 = (zp -  zt     );
	const float dx1 = (xp - (xt + 2));
	const float dy1 = (yp -  yt1    );
	const float dz1 = (zp - (zt + 2));
	const float d0 = dx0 * fn0.x + dy0 * fn0.y + dz0 * fn0.z;
	const float d1 = dx1 * fn1.x + dy1 * fn1.y + dz1 * fn1.z;
	const float s0 = xp + zp - xt - zt - p->radius;
	const float s1 = xp + zp - xt - zt - SQUARE_SIZE * 2 + p->radius;

	if ((d0 <= p->radius) && (s0 < SQUARE_SIZE))
		p->Collision();

	if ((d1 <= p->radius) && (s1 > -SQUARE_SIZE))
		p->Collision();

	return;
}
*/

inline static bool ClampInMapHeight(float3& from, float3& to)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const float top = readMap->GetCurrMaxHeight();
	const float skip = SkipAbove(from.y, to.y, top);

	if (skip == 0.0f)
		return false;

	// KT1: also for a ray that goes down but ends above the map's height. Its start was moved past its end, onto the highest ground,
	// where rounding could put it under the surface: a falling shell then burst in the air (L21727: 7 of 12 mortar pieces)
	if (skip < 0.0f) {
		// both `from` & `to` are above map's height
		from = -OnesVector;
		to   = -OnesVector;
		return true;
	}

	from += ((to - from) * skip);
	from.y = top;   // KT1: not a rounding error below it
	return true;
}


float CGround::LineGroundCol(float3 from, float3 to, bool synced)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const float* hm = readMap->GetSharedCornerHeightMap(synced);

	const float3 pfrom = from;

	// only for performance -> skip part that can impossibly collide
	// with the terrain, cause it is above map's current max height
	ClampInMapHeight(from, to);

	// handle special cases where the ray origin is out of bounds:
	// need to move <from> to the closest map-edge along the ray
	// (if both <from> and <to> are out of bounds, the ray might
	// still hit)
	// clamping <from> naively would change the direction of the
	// ray, hence we save the distance along it that got skipped
	ClampLineInMap(from, to);

	// ClampLineInMap & ClampInMapHeight set `from == to == vec(-1,-1,-1)`
	// in case the line is outside of the map
	if (from == to)
		return -1.0f;

	const float skippedDist = pfrom.distance(from);

	if (from.x == to.x && from.z == to.z) {
		// a vertical ray meets the ground where a unit would stand, as in the original
		const float height = InterpolateCornerHeight(from.x, from.z, hm);

		if (synced && from.y < height)
			return skippedDist;

		return (from.y >= height && to.y <= height) ? (from.y - height + skippedDist) : -1.0f;
	}

	if (synced) {
		// TODO: do this in unsynced too?
		// check if our start position is underground (assume ground is unpassable for cannons etc.)
		// compare against the surface the ray itself meets rather than the corner vertex of the square:
		// next to a steep rise that vertex can sit far above a start point that is well clear of
		// the ground, and a start exactly on the surface is not underground (LineGroundSquareCol
		// reports a hit at distance 0 for it if the ray points into the ground)
		if (from.y < FaceHeight(from.x, from.z, hm))
			return 0.0f + skippedDist;
	}

	const float dx = to.x - from.x;
	const float dz = to.z - from.z;
	const int dirx = (dx > 0.0f) ? 1 : -1;
	const int dirz = (dz > 0.0f) ? 1 : -1;

	// clamp since LineGroundSquareCol() operates on the 2 triangle faces comprising each heightmap square
	const float ffsx = std::clamp(from.x / SQUARE_SIZE, 0.0f, static_cast<float>(mapDims.mapx));
	const float ffsz = std::clamp(from.z / SQUARE_SIZE, 0.0f, static_cast<float>(mapDims.mapy));
	const float ttsx = std::clamp(  to.x / SQUARE_SIZE, 0.0f, static_cast<float>(mapDims.mapx));
	const float ttsz = std::clamp(  to.z / SQUARE_SIZE, 0.0f, static_cast<float>(mapDims.mapy));
	const int fsx = ffsx;
	const int fsz = ffsz;
	const int tsx = ttsx;
	const int tsz = ttsz;

	bool stopTrace = false;

	if ((fsx == tsx) && (fsz == tsz)) {
		// <from> and <to> are the same
		const float ret = LineGroundSquareCol(hm,  from, to,  fsx, fsz);

		if (ret >= 0.0f)
			return (ret + skippedDist);

		return -1.0f;
	}

	if (fsx == tsx) {
		// the ray stays in one column of squares
		const float ret = FirstHitAlong(fsz, tsz, [&](int zp) { return LineGroundSquareCol(hm,  from, to,  fsx, zp); });
		return (ret >= 0.0f) ? (ret + skippedDist) : -1.0f;
	}

	if (fsz == tsz) {
		// the ray stays in one row of squares
		const float ret = FirstHitAlong(fsx, tsx, [&](int xp) { return LineGroundSquareCol(hm,  from, to,  xp, fsz); });
		return (ret >= 0.0f) ? (ret + skippedDist) : -1.0f;
	}

	{
		// general case
		const float rdsx = SQUARE_SIZE / dx; // := 1 / (dx / SQUARE_SIZE)
		const float rdsz = SQUARE_SIZE / dz;

		// need to shift the `test`-point in case of negative directions (dir < 0)
		//    ___________
		//   |   |   |   |
		//   |___|___|___|
		//       ^cur
		//   ^cur + dir
		//   >   < range of int(cur + dir)
		//       ^wanted test point := cur - epsilon
		//
		// can set epsilon=0 and then handle the `beyond end` case (xn >= 1.0f && zn >= 1.0f) separately
		// (already need to do this because of floating point precision limits, so skipping epsilon does
		// notadd any additional performance cost nor precision issue)
		//
		// if `dir > 0` the wanted test point is identical to `cur + dir`
		const float testposx = (dx > 0.0f) ? 0.0f : 1.0f;
		const float testposz = (dz > 0.0f) ? 0.0f : 1.0f;

		int curx = fsx;
		int curz = fsz;

		for (unsigned int i = 0, n = Square(mapDims.mapxp1) + Square(mapDims.mapyp1); !stopTrace; i++) {
			// test for collision with the ground-square triangles
			const float ret = LineGroundSquareCol(hm,  from, to,  curx, curz);

			if (ret >= 0.0f)
				return (ret + skippedDist);

			// check if we reached the end already and need to stop the loop
			const bool endReached = ((curx == tsx && curz == tsz) || (Square(i) > n));
			const bool beyondEnd = (((curx - tsx) * dirx > 0) || ((curz - tsz) * dirz > 0));

			assert(!beyondEnd);

			stopTrace = (endReached || beyondEnd);

			// calculate `normalized position` of the next edge along x & z
			// dir; i.e. x = from.x + n * (to.x - from.x) where 0 <= n <= 1
			int nextx = curx + dirx;
			int nextz = curz + dirz;
			float xn = (nextx + testposx - ffsx) * rdsx;
			float zn = (nextz + testposz - ffsz) * rdsz;

			// handle the following 2 cases:
			//   1: (floor(to.x) == to.x) && (to.x < from.x)
			//     here xn = to.x but curx = to.x - 1 so
			//     we would be beyond the end of the ray
			//   2: floating point precision issues
			if ((nextx - tsx) * dirx > 0) { xn = 1337.0f; nextx = tsx; }
			if ((nextz - tsz) * dirz > 0) { zn = 1337.0f; nextz = tsz; }

			// advance to the next nearest edge in either x or z dir, or in the case we reached the end make sure
			// we set it to the exact square positions (floating point precision sometimes hinders us to hit it)
			if (xn >= 1.0f && zn >= 1.0f) {
				//assert(curx != nextx || curz != nextz);
				curx = nextx;
				curz = nextz;
			} else if (xn < zn) {
				assert(curx != nextx);
				curx = nextx;
			} else {
				assert(curz != nextz);
				curz = nextz;
			}
		}
	}

	return -1.0f;
}

float CGround::LineGroundCol(const float3 pos, const float3 dir, float len, bool synced)
{
	RECOIL_DETAILED_TRACY_ZONE;
	return (LineGroundCol(pos, pos + dir * std::max(len, 0.0f), synced));
}


float CGround::LinePlaneCol(const float3 pos, const float3 dir, float len, float hgt)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const float3 end = pos + dir * std::max(len, 0.0f);

	// no intersection if starting below or ending above (xz-)plane
	if (pos.y < hgt)
		return -1.0f;
	if (end.y > hgt)
		return -1.0f;

	// no intersection if going parallel to or away from (xz-)plane
	if (dir.y >= 0.0f)
		return (std::numeric_limits<float>::max());

	return ((pos.y - hgt) / -dir.y);
}


float CGround::LineGroundWaterCol(const float3 pos, const float3 dir, float len, bool testWater, bool synced)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const float terraDist = LineGroundCol(pos, dir, len, synced);
	if (!testWater)
		return terraDist;

	const float waterDist = LinePlaneCol(pos, dir, len, GetWaterLevel(pos.x, pos.z, synced));
	if (waterDist < 0.0f)
		return terraDist;

	const float3 end = pos + dir * waterDist;

	if (end.x < 0.0f || end.x > float3::maxxpos)
		return terraDist;
	if (end.z < 0.0f || end.z > float3::maxzpos)
		return terraDist;

	if (terraDist < 0.0f)
		return waterDist;

	return std::min(terraDist, waterDist);
}


float CGround::GetApproximateHeight(float x, float z, bool synced)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const float* heightMap = readMap->GetSharedCenterHeightMap(synced);

	const int xsquare = std::clamp(int(x) / SQUARE_SIZE, 0, mapDims.mapxm1);
	const int zsquare = std::clamp(int(z) / SQUARE_SIZE, 0, mapDims.mapym1);
	return heightMap[zsquare * mapDims.mapx + xsquare];
}


float CGround::GetApproximateHeightUnsafe(int x, int z, bool synced)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const float* heightMap = readMap->GetSharedCenterHeightMap(synced);
	return heightMap[z * mapDims.mapx + x];
}

const float* CGround::GetApproximateHeightUnsafePtr(int x, int z, bool synced)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const float* heightMap = readMap->GetSharedCenterHeightMap(synced);
	return &heightMap[z * mapDims.mapx + x];
}

float CGround::GetHeightAboveWater(float x, float z, bool synced)
{
	RECOIL_DETAILED_TRACY_ZONE;
	return std::max(0.0f, GetHeightReal(x, z, synced) - GetWaterLevel(x, z, synced));
}

float CGround::GetHeightReal(float x, float z, bool synced)
{
	RECOIL_DETAILED_TRACY_ZONE;
	return InterpolateCornerHeight(x, z, readMap->GetSharedCornerHeightMap(synced));
}

float CGround::GetOrigHeight(float x, float z)
{
	RECOIL_DETAILED_TRACY_ZONE;
	return InterpolateCornerHeight(x, z, readMap->GetOriginalHeightMapSynced());
}


const float3& CGround::GetNormal(float x, float z, bool synced)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const int xsquare = std::clamp(int(x) / SQUARE_SIZE, 0, mapDims.mapxm1);
	const int zsquare = std::clamp(int(z) / SQUARE_SIZE, 0, mapDims.mapym1);

	const float3* normalMap = readMap->GetSharedCenterNormals(synced);
	return normalMap[xsquare + zsquare * mapDims.mapx];
}

const float3& CGround::GetNormalAboveWater(float x, float z, bool synced)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (GetHeightReal(x, z, synced) <= 0.0f)
		return UpVector;

	return (GetNormal(x, z, synced));
}


float CGround::GetSlope(float x, float z, bool synced)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const int xhsquare = std::clamp(int(x) / (2 * SQUARE_SIZE), 0, mapDims.hmapx - 1);
	const int zhsquare = std::clamp(int(z) / (2 * SQUARE_SIZE), 0, mapDims.hmapy - 1);
	const float* slopeMap = readMap->GetSharedSlopeMap(synced);

	return slopeMap[xhsquare + zhsquare * mapDims.hmapx];
}


float3 CGround::GetSmoothNormal(float x, float z, bool synced)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const int sx = std::clamp(int(math::floor(x / SQUARE_SIZE)), 1, mapDims.mapx - 2);
	const int sz = std::clamp(int(math::floor(z / SQUARE_SIZE)), 1, mapDims.mapy - 2);

	const float dx = (x / SQUARE_SIZE) - sx;
	const float dz = (z / SQUARE_SIZE) - sz;

	int sx2;
	int sz2;
	float fx;
	float fz;

	if (dz > 0.5f) {
		sz2 = sz + 1;
		fz = dz - 0.5f;
	} else {
		sz2 = sz - 1;
		fz = 0.5f - dz;
	}

	if (dx > 0.5f) {
		sx2 = sx + 1;
		fx = dx - 0.5f;
	} else {
		sx2 = sx - 1;
		fx = 0.5f - dx;
	}

	const float ifz = 1.0f - fz;
	const float ifx = 1.0f - fx;

	const float3* normalMap = readMap->GetSharedCenterNormals(synced);

	const float3& n1 = normalMap[sz  * mapDims.mapx + sx ] * ifx * ifz;
	const float3& n2 = normalMap[sz  * mapDims.mapx + sx2] *  fx * ifz;
	const float3& n3 = normalMap[sz2 * mapDims.mapx + sx ] * ifx *  fz;
	const float3& n4 = normalMap[sz2 * mapDims.mapx + sx2] *  fx *  fz;

	return ((n1 + n2 + n3 + n4).Normalize());
}



float CGround::SimTrajectoryGroundColDist(const float3& trajStartPos, const float3& trajStartDir, const float3& acc, const float2& args)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// args.x := speed, args.y := length
	const float2 ips = GetMapBoundaryIntersectionPoints(trajStartPos, trajStartDir * XZVector * args.y);

	// outside map
	if (ips.y < 0.0f)
		return -1.0;

	const float minDist = args.y * std::max(0.0f, ips.x);
	const float maxDist = args.y * std::min(1.0f, ips.y);

	float3 pos = trajStartPos;
	float3 vel = trajStartDir * args.x;

	// sample heights along the trajectory of a virtual projectile launched
	// from <pos> with velocity <trajStartDir * speed>; <pos> is assumed to
	// start inside map
	while (pos.SqDistance2D(trajStartPos) < Square(minDist)) {
		vel += acc;
		pos += vel;
	}
	while (pos.y >= GetHeightReal(pos)) {
		vel += acc;
		pos += vel;
	}

	if (pos.SqDistance2D(trajStartPos) >= Square(maxDist))
		return -1.0f;

	return (math::sqrt(pos.SqDistance2D(trajStartPos)));
}

float CGround::TrajectoryGroundCol(const float3& trajStartPos, const float3& trajTargetDir, float length, float linCoeff, float qdrCoeff)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// trajTargetDir should be the normalized xz-vector from <trajStartPos> to the target
	const float3 dir = {trajTargetDir.x, linCoeff, trajTargetDir.z};
	const float3 alt = UpVector * qdrCoeff;

	// limit checking to the in-map part of the line
	const float2 ips = GetMapBoundaryIntersectionPoints(trajStartPos, dir * length);

	// outside map
	if (ips.y < 0.0f)
		return -1.0;

	const float minDist = length * std::max(0.0f, ips.x);
	const float maxDist = length * std::min(1.0f, ips.y);

	for (float dist = minDist; dist < maxDist; dist += SQUARE_SIZE) {
		const float3 pos = (trajStartPos + dir * dist) + (alt * dist * dist);

		#if 1
		if (GetApproximateHeight(pos) > pos.y)
			return dist;
		#else
		if (GetHeightReal(pos) > pos.y)
			return dist;
		#endif
	}

	return -1.0f;
}



int CGround::GetSquare(const float3& pos) {
	RECOIL_DETAILED_TRACY_ZONE;
	const int x = std::clamp((int(pos.x) / SQUARE_SIZE), 0, mapDims.mapxm1);
	const int z = std::clamp((int(pos.z) / SQUARE_SIZE), 0, mapDims.mapym1);

	return (x + z * mapDims.mapx);
};

