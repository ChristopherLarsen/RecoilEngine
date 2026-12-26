/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Placement core: the template bodies of PlacementRules.h (the caller's terrain and ground tests).
#ifndef KT1_PLACEMENT_RULES_INL
#define KT1_PLACEMENT_RULES_INL

#include <algorithm>
#include <cmath>
#include <limits>

namespace KT1::Core::Placement {

namespace Detail {
// place_rules Axis: the stride squares' centres, and the far edge when the size is not whole strides
void Axis(double a, double b, double stride, std::vector<double>& out);   // KT1 lint: allow double the Lua computes this in double (place_rules.lua)
bool LayerOk(const Layers& layers, float h, float minSurfaceDepth, bool hasSub, float minSubDepth);
inline Layers Only(bool Layers::*layer) { Layers l; l.*layer = true; return l; }
Rect Around(double x, double z, Half half);   // KT1 lint: allow double the Lua computes this in double (place_rules.lua)
} // namespace Detail

template<class HeightAt>
Terrain TestTerrain(const Layers& layers, HeightAt&& heightAt, const Rect& rect, float stride, float minSurfaceDepth,
	float variation, bool hasSub, float minSubDepth) {
	float lo = std::numeric_limits<float>::infinity();
	float hi = -std::numeric_limits<float>::infinity();
	std::vector<double> xs, zs;   // KT1 lint: allow double the Lua computes this in double (place_rules.lua)
	Detail::Axis(rect.x1, rect.x2, stride, xs);
	Detail::Axis(rect.z1, rect.z2, stride, zs);
	// R3 over a footprint no wider than one stride: its edges count for the slope; the layer test stays on the samples
	if (xs.size() == 1 || zs.size() == 1) {
		const std::vector<double> ex = xs.size() == 1 ? std::vector<double>{rect.x1, rect.x2} : xs;   // KT1 lint: allow double the Lua computes this in double (place_rules.lua)
		const std::vector<double> ez = zs.size() == 1 ? std::vector<double>{rect.z1, rect.z2} : zs;   // KT1 lint: allow double the Lua computes this in double (place_rules.lua)
		for (const double x: ex) {   // KT1 lint: allow double the Lua computes this in double (place_rules.lua)
			for (const double z: ez) {   // KT1 lint: allow double the Lua computes this in double (place_rules.lua)
				const float h = heightAt(static_cast<float>(x), static_cast<float>(z));
				lo = std::min(lo, h);
				hi = std::max(hi, h);
			}
		}
	}
	// WATER-1 G3: one layer for the whole site, as the original narrows its layer over the skirt (faf-re STIMap.cpp
	// func_LocationIsFree): a layer stays only while every sample suits it, so a site half on the beach and half in
	// the water is refused even for a kind that may stand on either.
	Layers whole = layers;
	for (const double x: xs) {   // KT1 lint: allow double the Lua computes this in double (place_rules.lua)
		for (const double z: zs) {   // KT1 lint: allow double the Lua computes this in double (place_rules.lua)
			const float h = heightAt(static_cast<float>(x), static_cast<float>(z));
			lo = std::min(lo, h);
			hi = std::max(hi, h);
			whole.land = whole.land && Detail::LayerOk(Detail::Only(&Layers::land), h, minSurfaceDepth, hasSub, minSubDepth);
			whole.seaFloor = whole.seaFloor && Detail::LayerOk(Detail::Only(&Layers::seaFloor), h, minSurfaceDepth, hasSub, minSubDepth);
			whole.water = whole.water && Detail::LayerOk(Detail::Only(&Layers::water), h, minSurfaceDepth, hasSub, minSubDepth);
			whole.sub = whole.sub && Detail::LayerOk(Detail::Only(&Layers::sub), h, minSurfaceDepth, hasSub, minSubDepth);
			if (!(whole.land || whole.seaFloor || whole.water || whole.sub)) return Terrain::WRONG_TERRAIN;   // R6: first
		}
	}
	// WATER-1 G4: a slope failure strips only the land and sea-floor layers; a floating or submerged structure
	// ignores the seabed's slope (faf-re STIMap.cpp func_LocationIsFree, flatness test)
	if (whole.water || whole.sub) return Terrain::OK;
	if (hi - lo > variation) return Terrain::TOO_STEEP;
	return Terrain::OK;
}

namespace Detail {
// the points of a rectangle's edges, every `stride`, both ends included
template<class Add>
void EachOnRing(const Rect& ring, float stride, Add&& add) {
	const float step = stride > 0 ? stride : 8.0f;
	for (float x = ring.x1; x < ring.x2 + 0.5f * step; x += step) {
		const float cx = std::min(x, ring.x2);
		add(cx, ring.z1);
		add(cx, ring.z2);
	}
	for (float z = ring.z1 + step; z < ring.z2; z += step) {
		add(ring.x1, z);
		add(ring.x2, z);
	}
}
} // namespace Detail

template<class HeightAt>
Heights RingHeights(HeightAt&& heightAt, const Rect& ring, float stride) {
	Heights h{std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()};
	Detail::EachOnRing(ring, stride, [&](float x, float z) {
		const float at = heightAt(x, z);
		h.lo = std::min(h.lo, at);
		h.hi = std::max(h.hi, at);
	});
	return h;
}

template<class HeightAt>
Heights AreaHeights(HeightAt&& heightAt, const Rect& area, float stride) {
	const float step = stride > 0 ? stride : 8.0f;
	Heights h{std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()};
	for (float z = area.z1; z < area.z2 + 0.5f * step; z += step) {
		for (float x = area.x1; x < area.x2 + 0.5f * step; x += step) {
			const float at = heightAt(std::min(x, area.x2), std::min(z, area.z2));
			h.lo = std::min(h.lo, at);
			h.hi = std::max(h.hi, at);
		}
	}
	return h;
}

template<class HeightAt>
bool TestRing(HeightAt&& heightAt, const Rect& ring, float stride, float variation, float unit) {
	if (!(variation < std::numeric_limits<float>::infinity())) return true;
	const Heights h = RingHeights(heightAt, ring, stride);
	const float base = std::ceil(h.lo / unit) * unit;
	return std::fabs(h.hi - base) <= variation && std::fabs(h.lo - base) <= variation;
}

template<class HeightAt>
bool TestArea(HeightAt&& heightAt, const Rect& area, float stride, float variation) {
	if (!(variation < std::numeric_limits<float>::infinity())) return true;
	const Heights h = AreaHeights(heightAt, area, stride);
	return h.hi - h.lo <= variation;
}

template<class IsFree>
void Plan(const Rect& site, const std::vector<SiteUnit>& units, const std::vector<int>& move, const PlanOptions& o,
	IsFree&& isFree, std::vector<Planned>& plan, std::vector<int>& none) {
	plan.clear();
	none.clear();
	std::vector<Rect> taken;
	std::vector<Spot> spots;
	for (const int i: move) {
		const SiteUnit& u = units[i];
		Spots(site, u, o.cell, o.rings, o.gap, spots);
		const Spot* found = nullptr;
		int tests = 0;
		for (const Spot& s: spots) {
			if (tests >= o.maxTests) break;
			const Rect r = Detail::Around(s.x, s.z, u.half);
			bool clash = false;
			for (const Rect& t: taken) {
				if (Overlap(r, t)) { clash = true; break; }
			}
			if (clash) continue;
			++tests;
			if (isFree(static_cast<float>(s.x), static_cast<float>(s.z), u)) { found = &s; break; }
		}
		if (found != nullptr) {
			plan.push_back({u.id, static_cast<float>(found->x), static_cast<float>(found->z)});
			taken.push_back(Detail::Around(found->x, found->z, u.half));
		} else {
			none.push_back(u.id);
		}
	}
}

template<class IsFree>
bool StandSpot(const Rect& skirt, float grow, Half unit, float cx, float cz, float bx, float bz, float step, int maxTests,
	IsFree&& isFree, float& outX, float& outZ) {
	const Rect keep{skirt.x1 - grow, skirt.z1 - grow, skirt.x2 + grow, skirt.z2 + grow};
	int tests = 0;
	for (int ring = 1; tests < maxTests; ++ring) {
		bool found = false;
		float best = std::numeric_limits<float>::max();
		for (int i = -ring; i <= ring; ++i) {
			for (int j = -ring; j <= ring; ++j) {
				if (std::max(i < 0 ? -i : i, j < 0 ? -j : j) != ring) continue;   // the ring's edge only
				const float x = cx + i * step, z = cz + j * step;
				const float lx = x - unit.x, lz = z - unit.z;   // the footprint's first cell
				if (!(keep.x1 > lx + step || lx > keep.x2 || keep.z1 > lz + step || lz > keep.z2)) continue;
				if (Overlap(Around(x, z, unit), skirt)) continue;
				if (++tests > maxTests) break;
				if (!isFree(x, z)) continue;
				const float d = (x - bx) * (x - bx) + (z - bz) * (z - bz);
				if (d < best) { best = d; outX = x; outZ = z; found = true; }
			}
		}
		if (found) return true;
	}
	return false;
}

} // namespace KT1::Core::Placement

#endif
