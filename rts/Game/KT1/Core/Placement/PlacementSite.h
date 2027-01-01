/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Placement core: the check of a structure at a site, game_placement.lua's GG.Placement.Check without the engine calls
// (REQ BLD-001 v12 R2, R6, R7, R10; BLD-002 v3; BLD-004 v3 R2, R6: one reason, in this order). The caller gives what the
// engine knows: the kind's facts, the map size, the terrain height, the structure in the way, the deposit test.
#ifndef KT1_PLACEMENT_SITE_H
#define KT1_PLACEMENT_SITE_H

#include "Berth.h"
#include "PlacementRules.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace KT1::Core::Placement {

// BLD-004 R6, in order. NONE: allowed
enum class Reason : uint8_t { NONE, NOT_LISTED, OUTSIDE_MAP, WRONG_TERRAIN, TOO_STEEP, OVERLAPS, ON_DEPOSIT, NO_DEPOSIT };
const char* ReasonText(Reason r);   // the Lua's text: "not in the builder's build list", ... ("" for NONE)

// what a kind needs under it (BLD-001 R7): a mass or a hydrocarbon deposit, or nothing
enum class DepositKind : uint8_t { NONE, MASS, HYDROCARBON };

// what Check needs of a kind (game_placement's per-kind tables)
struct Kind {
	bool structure = false;
	int xsize = 2, zsize = 2;          // engine squares
	bool fine = false;                 // customParams.supcom_footprint_squares
	DepositKind deposit = DepositKind::NONE;   // customParams.eco_needs_point / eco_needs_hydrocarbon
	Layers layers;
	float variation = 0;               // elmos, see LEVEL_EXTRA; deposit kinds and "unlimited": infinity
	float surfaceDepth = 0;            // elmos: the kind's own minimum water depth (WATER-1 G2), else 0; water and sub alike
	float skirtX = 0, skirtZ = 0;      // elmos, facing 0; > 0: the slope is measured on it, see levels (0: on the footprint)
	bool levels = true;                // the skirt is levelled at creation (UnitDef levelGround): the ring one square outside it counts, else its own area
	float placeX = 0, placeZ = 0;      // elmos, facing 0; > 0: the placement skirt, which must lie on the map too (DS-000113)
	float shiftX = 0, shiftZ = 0;      // elmos, facing 0: where the placement skirt's centre lies from the structure's (Berth.h TurnBerth)
};

struct SiteValues {
	float cell = 16, stride = 8;
	float mapX = 0, mapZ = 0;
};

// The part of the check that reads only the map and the ground: outside the map, wrong terrain, too steep. The order (CheckSite)
// and the placement preview (HudSites) both ask it, so they give one answer. bx, bz: the snapped position, once inside
template<class HeightAt>
Reason CheckGround(const Kind& k, float x, float z, int facing, const SiteValues& v, HeightAt&& heightAt, float& bx, float& bz) {
	const Half h = FootprintHalf(k.xsize, k.zsize, facing);
	auto outside = [&v](const Rect& r) { return r.x1 < 0 || r.z1 < 0 || r.x2 > v.mapX || r.z2 > v.mapZ; };
	if (outside(Around(x, z, h))) return Reason::OUTSIDE_MAP;                  // BLD-001 R6, as ordered
	SnapKind(x, z, k.xsize, k.zsize, facing, v.cell, k.fine, bx, bz);
	const Rect r = Around(bx, bz, h);
	if (outside(r)) return Reason::OUTSIDE_MAP;
	// PARITY DS-000113: the original refuses a site whose skirt, not only its footprint, leaves the map
	const BerthOffset to = TurnBerth(k.shiftX, k.shiftZ, facing);
	if (outside(Around(bx + to.x, bz + to.z, PlaceHalf(k.xsize, k.zsize, k.placeX > 0 && k.placeZ > 0, k.placeX, k.placeZ, facing)))) return Reason::OUTSIDE_MAP;
	// PARITY:FLATTEN-4 (BLD-002 v3 R3a, R3b): a kind that levels its skirt is tested on the ring one square outside it, any
	// other kind on the skirt's own area (faf-re STIMap.cpp 3670 to 3674)
	const bool skirt = k.skirtX > 0 && k.skirtZ > 0;
	constexpr float NO_LIMIT = std::numeric_limits<float>::infinity();
	switch (TestTerrain(k.layers, heightAt, r, v.stride, k.surfaceDepth, skirt ? NO_LIMIT : k.variation, true, k.surfaceDepth)) {   // the original strips water and sub on one MinWaterDepth
		case Terrain::WRONG_TERRAIN: return Reason::WRONG_TERRAIN;
		case Terrain::TOO_STEEP: return Reason::TOO_STEEP;
		case Terrain::OK: break;
	}
	if (!skirt) return Reason::NONE;
	const bool turned = (facing & 1) != 0;
	const float square = v.stride > 0 ? v.stride : 8.0f, out = k.levels ? square : 0.0f;
	const float hx = 0.5f * (turned ? k.skirtZ : k.skirtX), hz = 0.5f * (turned ? k.skirtX : k.skirtZ);
	// PARITY: only whole height points are read: both edges of a skirt that ends on half squares lose their fraction, the high edge
	// too, and the ring is one square outside those (faf-re STIMap.cpp 3503 to 3524, 3555 to 3590)
	const auto line = [square](float edge) { return std::trunc(edge / square) * square; };
	const Rect at{line(bx - hx) - out, line(bz - hz) - out, line(bx + hx) + out, line(bz + hz) + out};
	// BP1a: water counts over the same points as the slope: a skirt with one point under water takes no land building, one with a
	// point above the kind's own depth takes nothing that stands in water (faf-re STIMap.cpp 3683 to 3692)
	const Heights hs = k.levels ? RingHeights(heightAt, at, v.stride) : AreaHeights(heightAt, at, v.stride);
	Layers left = k.layers;
	if (hs.lo < 0) left.land = false;
	if (hs.hi > -k.surfaceDepth) left.seaFloor = left.water = left.sub = false;
	if (!(left.land || left.seaFloor || left.water || left.sub)) return Reason::WRONG_TERRAIN;
	// WATER-1 G4, BLD-002 v3 R3: steep ground takes away land and sea floor only (faf-re STIMap.cpp 3676 to 3681)
	if (left.water || left.sub) return Reason::NONE;
	const bool flat = k.levels ? TestRing(heightAt, at, v.stride, k.variation, 8.0f) : TestArea(heightAt, at, v.stride, k.variation);   // 8 elmos per map unit (OUT-0001)
	return flat ? Reason::NONE : Reason::TOO_STEEP;
}

// heightAt(x, z) -> float; occupied(bx, bz) -> bool (a structure clashes with the snapped site, place_rules SiteClash);
// onPoint(want, x, z, hx, hz, fine) -> bool: a deposit of `want` under the footprint at the ORDERED position, as the Lua;
// NONE: any deposit under the skirt, round the snapped position. listed: the builder may build it (true when there is no builder). Returns the reason; bx, bz: the
// snapped build position (set once the order is inside).
template<class HeightAt, class Occupied, class OnPoint>
Reason CheckSite(const Kind& k, float x, float z, int facing, bool listed, const SiteValues& v, HeightAt&& heightAt,
	Occupied&& occupied, OnPoint&& onPoint, float& bx, float& bz) {
	bx = x;
	bz = z;
	if (!k.structure) return Reason::NONE;
	if (!listed) return Reason::NOT_LISTED;
	if (const Reason ground = CheckGround(k, x, z, facing, v, heightAt, bx, bz); ground != Reason::NONE) return ground;
	const Rect r = Around(bx, bz, FootprintHalf(k.xsize, k.zsize, facing));
	if (occupied(bx, bz)) return Reason::OVERLAPS;                             // BLD-001 R2
	// the original refuses any other structure whose skirt covers a deposit (faf-re STIMap.cpp, OCCUPY_Check); an
	// extractor still matches on its footprint
	float dhx = (r.x2 - r.x1) / 2, dhz = (r.z2 - r.z1) / 2;
	if (k.deposit == DepositKind::NONE) {
		const bool turned = (facing & 1) != 0;
		const float sx = std::max(k.skirtX, k.placeX), sz = std::max(k.skirtZ, k.placeZ);   // a naval factory gives its skirt as place_x, place_z only
		dhx = std::max(dhx, 0.5f * (turned ? sz : sx));
		dhz = std::max(dhz, 0.5f * (turned ? sx : sz));
	}
	const bool any = k.deposit == DepositKind::NONE;
	const BerthOffset to = TurnBerth(k.shiftX, k.shiftZ, facing);
	const bool onDeposit = onPoint(k.deposit, any ? bx + to.x : x, any ? bz + to.z : z, dhx, dhz, k.fine);
	if (k.deposit != DepositKind::NONE) return onDeposit ? Reason::NONE : Reason::NO_DEPOSIT;   // R7, last
	if (onDeposit) return Reason::ON_DEPOSIT;                                  // other kinds may not sit on one
	return Reason::NONE;
}

} // namespace KT1::Core::Placement

#endif
