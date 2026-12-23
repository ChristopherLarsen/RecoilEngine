/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: where an air transport sets its riders down (parity with the original's unload and move tasks and its detach
// check, faf-re CUnitUnloadUnits, CUnitMoveTask, CAiTransportImpl, read for reference). No engine include.

#ifndef KT1_CORE_CARGO_DROP_SEARCH_H
#define KT1_CORE_CARGO_DROP_SEARCH_H

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <algorithm>
#include <optional>
#include <span>
#include <vector>

namespace KT1::Core::Cargo {

struct DropPoint {
	float x = 0, z = 0;
};

constexpr int32_t DROP_RINGS = 15;        // PARITY (Unit::PrepareMove): it stops after the ring that brings its count to 900: 4 x 15 x 16 = 960
constexpr float DROP_STEP_SIDES = 2.0f;   // PARITY: places lie two footprint sides of the transport apart

constexpr float DROP_MAX_STEP = 0.25f;    // PARITY: Footprint.MaxSlope of every air transport: map units up per map unit along
constexpr float SQUARE = 8.0f;            // elmos in a map unit, which is one height square

// The first height square of a transport's square of `side` squares about a coordinate (elmos). PARITY (PrepareMove): rounded to
// the nearest square.
constexpr int32_t FirstSquare(float at, int32_t side) {
	const float v = at / SQUARE - static_cast<float>(side) * 0.5f + 0.5f;
	const int32_t i = static_cast<int32_t>(v);
	return (static_cast<float>(i) > v) ? i - 1 : i;
}

// Whether the ground carries a transport's whole square: every corner dry, no step between two neighbours over the slope limit.
// PARITY (OCCUPY_MobileCheck; PrepareMove gives an aircraft the land layer alone, so water never fits): the square is the longer
// footprint side both ways. height(x, z): elmos above the water, by height corner.
template<class Height>
bool LandCarries(int32_t x0, int32_t z0, int32_t side, Height&& height) {
	for (int32_t z = z0; z <= z0 + side; ++z) {
		for (int32_t x = x0; x <= x0 + side; ++x) {
			const float h = height(x, z);
			if (h < 0) return false;
			if (x > x0 && std::abs(h - height(x - 1, z)) > DROP_MAX_STEP * SQUARE) return false;
			if (z > z0 && std::abs(h - height(x, z - 1)) > DROP_MAX_STEP * SQUARE) return false;
		}
	}
	return true;
}

// The place nearest to the ordered point where a drop fits: the point itself, then square rings outward. The first ring
// with a fitting place decides, and in it the place nearest to the transport (`from`; ties keep the scan order).
template<class Fits>
std::optional<DropPoint> NearestDrop(DropPoint point, DropPoint from, float step, Fits&& fits) {
	for (int32_t ring = 0; ring <= DROP_RINGS; ++ring) {
		std::optional<DropPoint> best;
		float bestD2 = 0;
		for (int32_t x = -ring; x <= ring; ++x) {   // PARITY: x first, so a tie goes to the west
			for (int32_t z = -ring; z <= ring; ++z) {
				if (std::max(std::abs(x), std::abs(z)) != ring) continue;
				const DropPoint p{point.x + static_cast<float>(x) * step, point.z + static_cast<float>(z) * step};
				const float dx = p.x - from.x, dz = p.z - from.z;
				const float d2 = dx * dx + dz * dz;
				if (best && d2 >= bestD2) continue;
				if (!fits(p)) continue;
				best = p;
				bestD2 = d2;
			}
		}
		if (best) return best;
	}
	return std::nullopt;
}

// The riders let go together with the first one: only those that can stand where they hang. The others stay aboard.
template<class Rider, class Stands>
std::vector<Rider> RidersToRelease(std::span<const Rider> rest, Stands&& stands) {
	std::vector<Rider> out;
	for (const Rider& r : rest) if (stands(r)) out.push_back(r);
	return out;
}

// Who goes at one unload, in this order. PARITY (TransportDetachUnit): each is checked where it hangs, the first one too; from any
// other transport (`together` false) the first goes on the word of the ordered point alone.
template<class Rider, class Stands>
std::vector<Rider> UnloadRiders(const Rider& first, std::span<const Rider> rest, bool together, Stands&& stands) {
	std::vector<Rider> out;
	if (!together || stands(first)) out.push_back(first);
	for (const Rider& r : RidersToRelease(rest, stands)) out.push_back(r);
	return out;
}

// Where a rider let go in the air walks once it has landed. PARITY (TransportDetachUnit: it is detached where it hangs and its
// move is ended, nothing else): a transport that sets everyone down together leaves each rider where it came down. One point
// for all would send a whole load onto the same spot. Any other transport: the ordered point.
constexpr DropPoint AfterLanding(bool unloadAll, DropPoint rider, DropPoint ordered) { return unloadAll ? rider : ordered; }

} // namespace KT1::Core::Cargo

#endif
