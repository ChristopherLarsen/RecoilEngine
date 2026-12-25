/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Ballistics core cases against values worked from the original's formulas (docs/parity/ballistics.md in the game repo).

#include <cmath>
#include <optional>

#include "Game/KT1/Core/Ballistics/Ballistics.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Ballistics;
} // namespace

KT1_CASE("BAL-BARREL", "the shell leaves along the barrel only when the weapon asks for it; without the setting it keeps the solution") {
	const Vec barrel{0.6f, 0.8f, 0}, solution{0, 0.6f, 0.8f};
	KT1_CHECK(LaunchModeOf("barrel") == LaunchMode::Barrel && LaunchModeOf("down") == LaunchMode::StraightDown);
	KT1_CHECK(LaunchModeOf("solution") == LaunchMode::Solution && LaunchModeOf("") == LaunchMode::Solution);
	const Vec b = LaunchAxis(barrel, solution, LaunchMode::Barrel);
	KT1_CHECK(b.x == 0.6f && b.y == 0.8f && b.z == 0);
	const Vec s = LaunchAxis(barrel, solution, LaunchMode::Solution);
	KT1_CHECK(s.x == 0 && s.y == 0.6f && s.z == 0.8f);
	KT1_CHECK(LaunchAxis(Vec{}, solution, LaunchMode::Barrel).z == 0.8f);   // no muzzle direction: keep the solution
	const Vec d = LaunchAxis(barrel, solution, LaunchMode::StraightDown);
	KT1_CHECK(d.x == 0 && d.y == -1 && d.z == 0);
	const Vec u = LaunchAxis(barrel, solution, LaunchModeOf("up"));
	KT1_CHECK(u.x == 0 && u.y == 1 && u.z == 0);
}

KT1_CASE("BAL-ONE-PITCH", "a launcher that stands at one pitch sends its shot off at that pitch, whichever way it faces") {
	KT1_CHECK(OnePitch(true, 0));
	KT1_CHECK(!OnePitch(false, 0));    // no stated pitch: a gun without an aim of its own, as before
	KT1_CHECK(!OnePitch(true, 5));     // any play at all: it is aimed
	const float up = 65 * 3.14159265f / 180, c = std::cos(up), s = std::sin(up);
	for (const Vec barrel : {Vec{0, 0, 1}, Vec{-1, 0, 0}, Vec{0.6f, 0, -0.8f}, Vec{0.3f, 0.5f, 0.4f}, Vec{0.3f, -0.5f, 0.4f}}) {
		const Vec d = AtPitch(barrel, c, s);
		const float flat = std::sqrt(barrel.x * barrel.x + barrel.z * barrel.z);
		KT1_CHECK(std::fabs(d.y - s) < 1e-6f);
		KT1_CHECK(std::fabs(d.x - barrel.x / flat * c) < 1e-6f && std::fabs(d.z - barrel.z / flat * c) < 1e-6f);
		KT1_CHECK(std::fabs(d.x * d.x + d.y * d.y + d.z * d.z - 1) < 1e-5f);
	}
	const Vec upright = AtPitch(Vec{0, 1, 0}, c, s);
	KT1_CHECK(upright.x == 0 && upright.y == 1 && upright.z == 0);
}

KT1_CASE("BAL-BOMB", "CMB-003-K: release point from the fall; inside the threshold release; 1-2x only once the point is passed and the target is >= 0.866 ahead") {
	// level flight at 2 per step, 20 up, gravity 0.1 per step^2: fall time 20 steps, release 40 short of the target
	const auto p = BombDropPoint(Vec{2, 0, 0}, 0.1f, Vec{40, 0, 0}, Vec{0, 20, 0});
	KT1_CHECK(p && std::fabs(p->x) < 1e-3f && std::fabs(p->z) < 1e-6f);
	KT1_CHECK(!BombDropPoint(Vec{2, 0, 0}, 0, Vec{40, 0, 0}, Vec{0, 20, 0}));   // no gravity: no fall time
	KT1_CHECK(!BombDropPoint(Vec{2, 0, 0}, 0.1f, Vec{40, 30, 0}, Vec{0, 20, 0}));   // target above, no climb: never reached
	// vertical speed 1.5: root 2.5, 40 steps; a dive counts as a climb of the same size (the original's rule)
	const auto up = BombDropPoint(Vec{2, 1.5f, 0}, 0.1f, Vec{80, 0, 0}, Vec{0, 20, 0});
	const auto down = BombDropPoint(Vec{2, -1.5f, 0}, 0.1f, Vec{80, 0, 0}, Vec{0, 20, 0});
	KT1_CHECK(up && down && std::fabs(up->x) < 1e-3f && std::fabs(down->x) < 1e-3f);

	const Vec plane{0, 20, 0}, nose{1, 0, 0}, tgt{40, 0, 0};
	const float H = 0.866f;
	KT1_CHECK(BombRelease(1, 2, plane, nose, Vec{5, 0, 0}, tgt, 10, H));        // inside the threshold
	KT1_CHECK(!BombRelease(1, 2, plane, nose, Vec{15, 0, 0}, tgt, 10, H));      // 1-2x, point still ahead
	KT1_CHECK(BombRelease(1, 2, plane, nose, Vec{-15, 0, 0}, tgt, 10, H));      // 1-2x, passed, target ahead
	KT1_CHECK(!BombRelease(1, 2, plane, nose, Vec{-15, 0, 0}, Vec{0.8f, 0, 30}, 10, H));   // target 0.8 ahead < 0.866
	KT1_CHECK(BombRelease(1, 2, plane, nose, Vec{-15, 0, 0}, Vec{0.9f, 0, 30}, 10, H));
	KT1_CHECK(!BombRelease(1, 2, plane, nose, Vec{-25, 0, 0}, tgt, 10, H));     // 2x or more
	KT1_CHECK(!BombRelease(0.4f, 2, plane, nose, Vec{5, 0, 0}, tgt, 10, H));    // under a quarter of top speed
	KT1_CHECK(!BombRelease(1, 2, plane, nose, std::nullopt, tgt, 10, H));       // no drop point
}

KT1_RATE_CASE("CMB-003-K-L", "a bomber in level flight releases at the first step its release point is near enough, late in the outer window only once it is behind, and never from 2.5 radii aside") {
	// SF-CMB-3B in elmos: speed 20 map units a second, height 15, drop_radius 3, the target on flat ground at the origin
	const float sps = testCase.StepsPerSecond(), radius = 24, ahead = 0.866f * 8;
	const Vec vel{160 / sps, 0, 0}, nose{1, 0, 0}, target{0, 0, 0};
	const float g = 90 / (sps * sps);
	struct Release { bool any = false; float x = 0, point = 0, before = 1e9f; };
	const auto fly = [&](float aside) {
		Release r;
		for (float x = -600; x < 200 && !r.any; x += vel.x) {
			const Vec plane{x, 120, aside};
			const auto drop = BombDropPoint(vel, g, target, plane);
			KT1_CHECK(drop.has_value());
			if (!drop) return r;
			r.any = BombRelease(160, 160, plane, nose, drop, target, radius, ahead);
			const float dx = drop->x - x, dz = drop->z - aside;
			if (r.any) { r.x = x; r.point = drop->x; }
			else r.before = std::sqrt(dx * dx + dz * dz);
		}
		return r;
	};
	const Release line = fly(0);
	KT1_CHECK(line.any && line.point - line.x < radius && line.before >= radius);   // K: the first step inside the radius
	KT1_CHECK(line.point - line.x > radius - vel.x - 0.01f);
	const Release wide = fly(1.5f * radius);                                          // K: only the outer window can take it
	KT1_CHECK(wide.any && wide.x >= wide.point && wide.x - wide.point < vel.x + 0.01f);
	KT1_CHECK(target.x - wide.x >= ahead);
	KT1_CHECK(!fly(2.5f * radius).any);                                               // L
}

KT1_CASE("BAL-BOMB-SIDE", "CMB-003-L: a release point 2.5 x drop_radius to the side of the flight line: no release, however the target lies") {
	const Vec plane{0, 20, 0}, nose{1, 0, 0}, tgt{40, 0, 0};
	const float H = 0.866f;
	KT1_CHECK(!BombRelease(1, 2, plane, nose, Vec{0, 0, 25}, tgt, 10, H));     // 2.5x to the right
	KT1_CHECK(!BombRelease(1, 2, plane, nose, Vec{0, 0, -25}, tgt, 10, H));    // 2.5x to the left
	KT1_CHECK(!BombRelease(1, 2, plane, nose, Vec{0, 0, 25}, Vec{0.9f, 0, 30}, 10, H));   // a target ahead does not help
	KT1_CHECK(BombRelease(1, 2, plane, nose, Vec{0, 0, 5}, tgt, 10, H));       // control: half the radius to the side releases
}

KT1_CASE("BAL-LEAD", "the flight time is solved again for the predicted place, ten rounds at most, over the shot's flat speed") {
	const float close = 3;   // 0.1 s at 30 steps a second
	KT1_CHECK(LeadSteps(Vec{300, 50, 400}, Vec{}, 5, close) == 100);                       // still: the flat distance alone
	const float away = LeadSteps(Vec{800, 0, 0}, Vec{4, 0, 0}, 8, close);                  // half as fast as the shot: 200 steps
	KT1_CHECK(away > 190 && away <= 200);                                                  // one solve gave 100
	const float across = LeadSteps(Vec{800, 0, 0}, Vec{0, 0, 4}, 8, close);                // 100 / sqrt(1 - 1/4)
	KT1_CHECK(std::fabs(across - 115.47f) < 1.5f);
	const float nearing = LeadSteps(Vec{800, 0, 0}, Vec{-4, 0, 0}, 8, close);              // 100 / 1.5
	KT1_CHECK(std::fabs(nearing - 66.67f) < 1.5f);
	KT1_CHECK(LeadSteps(Vec{800, 0, 0}, Vec{8, 0, 0}, 8, close) == 1100);                  // never caught: ends after the tenth round
	KT1_CHECK(LeadSteps(Vec{800, 0, 0}, Vec{4, 0, 0}, 0, close) == 0);
	KT1_CHECK(std::fabs(LeadSpeed(10, true, Vec{0.36f, 0.8f, 0.48f}) - 6) < 1e-5f);        // a raised barrel: a slower shell over the ground
	KT1_CHECK(LeadSpeed(10, true, Vec{0, 0, 1}) == 10 && LeadSpeed(10, true, Vec{0, 1, 0}) == 0);   // level; upright: no lead
	KT1_CHECK(std::fabs(LeadSpeed(10, true, Vec{0.01f, 0.99995f, 0}) - 0.1f) < 1e-5f);     // nearly upright: it leads very far
	KT1_CHECK(LeadSpeed(10, false, Vec{0, 1, 0}) == 10 && LeadSpeed(10, false, Vec{0.6f, 0.8f, 0}) == 10);   // a missile or a bolt
}

KT1_CASE("BAL-LEAD-FAR", "an almost upright barrel does not lead past FAR_LEAD: a fighter passing over unit 6283's gun, long game b, frame 52183") {
	const float close = 3;
	const Vec off{-12.67f, 101.9f, -3.07f}, vel{3.562255859f, 0.148086548f, 0.985595703f};
	const auto lead = [&](const Vec& v, float t) { return std::sqrt(v.x * v.x + v.z * v.z) * t; };
	for (const Vec barrel : {Vec{0.0103438f, 0.9999285f, 0.0052326f}, Vec{0.0103439f, 0.9999285f, 0.0052326f}, Vec{0.0011f, 0.9999994f, 0}}) {
		const float t = LeadSteps(off, vel, LeadSpeed(24, true, barrel), close);
		KT1_CHECK(std::fabs(lead(vel, t) - FAR_LEAD) < 1);   // it was 2.7 * 10^13 for the first
	}
	KT1_CHECK(lead(vel, LeadSteps(off, vel, 24, close)) < 5);   // the same target from a level barrel
	KT1_CHECK(LeadSteps(Vec{800, 0, 0}, Vec{}, 0.0001f, close) == 800 / 0.0001f);   // a target that stands still has no lead to limit
}
