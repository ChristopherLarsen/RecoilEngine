/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// DESIGN: Human T3-AIR-GUN-A R6, in elmos. Only the two outlets move on the engine pods.
#pragma once

#include <algorithm>
#include <iterator>

namespace KT1::Core::UnitScript::RocketVtol {
constexpr float QUARTER = 1.5707963267948966f;
constexpr float GEAR = 0.428f;
constexpr float GEAR_RATE = GEAR / 0.5f; // full stroke in half a second
struct Landing { float body, shoe; };
inline Landing Gear(bool down) { return down ? Landing{GEAR, -GEAR} : Landing{}; }

constexpr float RECOIL = 0.060f;
constexpr float FLASH_CLEARANCE = 0.090f;

struct Rig {
	int left = -1, right = -1;
	int otherYaw = -1, otherMuzzle = -1;
	int feed = -1, slide = -1, feedB = -1, slideB = -1;
	bool Active() const { return left >= 0 && right >= 0; }
	bool Twin() const { return Active() && otherYaw >= 0 && otherMuzzle >= 0 && feed >= 0 && slide >= 0 && feedB >= 0 && slideB >= 0; }
};

template<class Find>
Rig Bind(Find find) {
	return {find("vector_l"), find("vector_r"), find("turret1b"), find("muzzle1b"),
	        find("feed1"), find("slide1"), find("feed1b"), find("slide1b")};
}

// Same transition threshold as other VTOLs, using forward velocity only.
// R6 has a one-second Vector clip. Local -Y rotates toward -Z about positive X.
inline float Outlet(bool flying, float forward, float vmax) {
	return flying && forward >= 0.25f * std::max(vmax, 1.0f) ? QUARTER : 0.0f;
}

// Pitch trunnion clearance measured on R6. Sign is relative to this cheek,
// negative across the nose. Both nested slides contribute half the travel.
// For aft bearings, bring both slides to the same stroke at the wrap. This
// keeps the model continuous through +/-180 without changing the firing arc.
inline float Guide(float outwardDegrees) {
	struct Stop { float yaw, travel; };
	constexpr Stop stops[] = {{-90,1.390f}, {-75,1.258f}, {-60,1.083f}, {-45,0.850f},
	                         {-30,0.450f}, {-20,0.168f}, {-10,0}, {80,0}, // KT1 lint: allow frame-literal yaw in degrees
	                         {90,0.154f}, {180,1.390f}};
	if (outwardDegrees <= stops[0].yaw) return 0.5f * stops[0].travel;
	for (std::size_t i = 1; i < std::size(stops); ++i) {
		const auto& prev = stops[i-1];
		const auto& next = stops[i];
		if (outwardDegrees < next.yaw) {
			const float t = (outwardDegrees - prev.yaw) / (next.yaw - prev.yaw);
			return 0.5f * (prev.travel + t * (next.travel - prev.travel));
		}
	}
	return 0.5f * stops[std::size(stops)-1].travel;
}

// FireWeapon precedes the projectile's QueryWeapon. Use the same one-based
// shot number for both, including on reload after restoring a saved game.
inline int Tip(int first, int second, int shot) {
	return shot > 0 && shot % 2 == 0 ? second : first;
}

// Two-sided ray against one posed triangle. Accept either winding and skip
// degenerate faces, the reverse ray and misses.
template<class Vec>
float Exit(const Vec& origin, const Vec& direction, const Vec& a, const Vec& b, const Vec& c) {
	const auto e = b - a, f = c - a;
	const auto p = direction.cross(f);
	const float det = e.dot(p);
	if (det > -1.0e-8f && det < 1.0e-8f) return 0;
	const auto s = origin - a, q = s.cross(e);
	const float u = s.dot(p) / det, v = direction.dot(q) / det;
	if (u < 0 || v < 0 || u + v > 1) return 0;
	return std::max(0.0f, f.dot(q) / det);
}
}
