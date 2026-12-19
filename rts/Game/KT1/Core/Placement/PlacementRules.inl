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
	for (const double x: xs) {   // KT1 lint: allow double the Lua computes this in double (place_rules.lua)
		for (const double z: zs) {   // KT1 lint: allow double the Lua computes this in double (place_rules.lua)
			const float h = heightAt(static_cast<float>(x), static_cast<float>(z));
			lo = std::min(lo, h);
			hi = std::max(hi, h);
			if (!Detail::LayerOk(layers, h, minSurfaceDepth, hasSub, minSubDepth)) return Terrain::WRONG_TERRAIN;   // R6: first
		}
	}
	if (hi - lo > variation) return Terrain::TOO_STEEP;
	return Terrain::OK;
}

template<class HeightAt>
bool TestRing(HeightAt&& heightAt, const Rect& ring, float stride, float variation, float unit) {
	if (!(variation < std::numeric_limits<float>::infinity())) return true;
	std::vector<float> hs;
	const auto add = [&](float x, float z) { hs.push_back(heightAt(x, z)); };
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
	float lo = std::numeric_limits<float>::infinity();
	for (const float h: hs) lo = std::min(lo, h);
	const float base = std::ceil(lo / unit) * unit;
	for (const float h: hs) {
		if (std::fabs(h - base) > variation) return false;
	}
	return true;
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

} // namespace KT1::Core::Placement

#endif
