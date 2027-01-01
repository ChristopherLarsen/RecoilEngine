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

constexpr float DROP_MAX_SLOPE = 0.25f;   // PARITY: Footprint.MaxSlope of all ten transports: rise over run (UEA0107_unit.bp:185)

// PARITY: faf-re Unit.cpp:15560-15640 (PrepareMove of an aircraft with a land goal). The drop place has to suit the TRANSPORT, not a rider: a
// square of its longer side (`side` map squares of `square` elmos), free of structures and standing units, no steeper than its own
// limit. With the centre in water the square may lie in water, if the order itself was on water and the transport lands there (all but giants).
// heightAt(x, z) -> float, 0 the water line; taken(x1, z1, x2, z2) -> bool: a structure or a standing unit is in that square.
template<class HeightAt, class Taken>
bool TransportFits(DropPoint centre, int32_t side, float square, bool landsOnWater, HeightAt&& heightAt, Taken&& taken) {
	const float half = 0.5f * static_cast<float>(side) * square;
	const float x0 = centre.x - half, z0 = centre.z - half;
	if (taken(x0, z0, centre.x + half, centre.z + half)) return false;
	const bool inWater = heightAt(centre.x, centre.z) < 0;
	if (inWater && !landsOnWater) return false;
	const float most = DROP_MAX_SLOPE * square;
	const auto edge = [&](float a, float b) {
		if (a < 0 && b < 0) return inWater;
		return (inWater || (a >= 0 && b >= 0)) && std::fabs(a - b) <= most;
	};
	const auto at = [&](int32_t i, int32_t k) { return heightAt(x0 + static_cast<float>(i) * square, z0 + static_cast<float>(k) * square); };
	for (int32_t k = 0; k <= side; ++k) {
		for (int32_t i = 0; i <= side; ++i) {
			const float h = at(i, k);
			if (i < side && !edge(h, at(i + 1, k))) return false;
			if (k < side && !edge(h, at(i, k + 1))) return false;
		}
	}
	return true;
}

// A load still on its way down is in no blocking map, yet it will stand there: whether its own square of `w` x `d` elmos around `at` reaches
// into the place (x1, z1)..(x2, z2). Touching sides do not. PARITY: a unit let go takes its cells at once (TransportDetachUnit)
constexpr bool FallsInto(DropPoint at, float w, float d, float x1, float z1, float x2, float z2) {
	return at.x + 0.5f * w > x1 && at.x - 0.5f * w < x2 && at.z + 0.5f * d > z1 && at.z - 0.5f * d < z2;
}

// Whether a transport sets its whole load down in one step at a place chosen for itself. PARITY: the original does so for every
// transport, the T2 gunship with its one place too (UEA0203: TRANSPORTATION). Here the definition says so (`unloadAll`), or it has
// room for one unit only, which needs no switch. One with a set-down interval of its own lets them go one by one.
constexpr bool LetsGoTogether(bool unloadAll, float intervalS, int32_t most) { return intervalS <= 0 && (unloadAll || most == 1); }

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
