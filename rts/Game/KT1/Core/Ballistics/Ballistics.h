/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Ballistics core: the launch direction of a shell and the release of a bomb, matched to the community-patched
// original (docs/parity/ballistics.md in the game repo). Header only, no engine include. Units: distance in elmos, time
// in sim steps; g is the downward acceleration per step squared (positive).

#ifndef KT1_CORE_BALLISTICS_BALLISTICS_H
#define KT1_CORE_BALLISTICS_BALLISTICS_H

#include <cmath>
#include <optional>
#include <string_view>

namespace KT1::Core::Ballistics {

struct Vec { float x = 0, y = 0, z = 0; };

// ---- launch direction (PARITY:BAL-BARREL) ---------------------------------------------------------------------------

// The shell leaves along the barrel as it points now, not along the solved aim, unless the weapon asks for the solution.
// Straight-down ordnance leaves along -y, and "up" is for a launcher whose original launch bone points straight up while our
// muzzle has no direction of its own (UES0304). A weapon without the setting keeps the solution (the engine's own rule).
enum class LaunchMode { Solution, Barrel, StraightDown, StraightUp };
inline LaunchMode LaunchModeOf(std::string_view setting) {   // customParams.launch_axis
	return setting == "barrel" ? LaunchMode::Barrel : setting == "down" ? LaunchMode::StraightDown
		: setting == "up" ? LaunchMode::StraightUp : LaunchMode::Solution;
}
inline Vec LaunchAxis(const Vec& barrel, const Vec& solution, LaunchMode mode) {
	if (mode == LaunchMode::StraightDown) return Vec{0, -1, 0};
	if (mode == LaunchMode::StraightUp) return Vec{0, 1, 0};
	const bool pointed = barrel.x != 0 || barrel.y != 0 || barrel.z != 0;   // a muzzle with no direction keeps the solution
	return mode == LaunchMode::Barrel && pointed ? barrel : solution;
}

// A launcher that stands at one pitch: its data states the pitch and leaves it no play. PARITY: lua/sim/Weapon.lua:365-369, both
// ends of the firing arc are TurretPitch when TurretPitchRange is 0 (XAS0306's two missile racks, 65 degrees). Its shot leaves
// at that pitch; whether it is on target is another matter (UnitScript Shots.h PitchOnTarget). customParams.pitch_center and pitch_range, degrees
inline bool OnePitch(bool centreStated, float range) { return centreStated && range <= 0; }
// the direction that faces where the barrel does and rises at the pitch whose cosine and sine are given (from the caller: synced
// code takes them from math::). A barrel that stands upright faces nowhere and keeps its own direction
inline Vec AtPitch(const Vec& barrel, float cosPitch, float sinPitch) {
	const float flat = std::sqrt(barrel.x * barrel.x + barrel.z * barrel.z);
	if (!(flat > 1e-4f)) return barrel;
	return Vec{barrel.x / flat * cosPitch, sinPitch, barrel.z / flat * cosPitch};
}

// ---- lead (PARITY:BAL-LEAD) -----------------------------------------------------------------------------------------

// The speed a turret leads by. A gravity shell: its speed over the ground when it leaves along the muzzle, and 0 (no lead)
// from an upright one. Any other shot: its full speed, a guided one's its top speed. PARITY: faf-re ai/CAimManipulator.cpp:
// 457-468, 1063-1088
inline float LeadSpeed(float speed, bool gravity, const Vec& muzzle) {
	constexpr float UPRIGHT = 0.001f;
	if (!gravity) return speed;
	const float flat = std::sqrt(muzzle.x * muzzle.x + muzzle.z * muzzle.z);
	return flat > UPRIGHT ? speed * flat : 0.0f;
}
// The flight time a turret leads by: the flat distance over the shot's flat speed, solved again for the place the target
// will be at, until it changes by `close` or less (0.1 s in the original), ten rounds at most. A target that outruns the
// shot ends after the tenth. PARITY: faf-re ai/CAimManipulator.cpp:450-499. off: the target from the muzzle; vel: its velocity
// A barrel that stands almost upright has nearly no flat speed, and ten rounds then lead by millions of elmos and more, where the
// last bit of the barrel's direction decides the result. A lead that passes FAR_LEAD, well past the largest map (81 km is 32,768
// elmos), stops there: still off every map and along the target's course, so out of reach as in the original, which has no limit
inline constexpr float FAR_LEAD = 100000;
inline float LeadSteps(const Vec& off, const Vec& vel, float flatSpeed, float close) {
	constexpr int ROUNDS = 10;
	if (!(flatSpeed > 0)) return 0;   // no lead
	const auto flight = [&](float t) {
		const float x = off.x + vel.x * t, z = off.z + vel.z * t;
		return std::sqrt(x * x + z * z) / flatSpeed;
	};
	const float pace = std::sqrt(vel.x * vel.x + vel.z * vel.z);
	const float longest = pace > 0 ? FAR_LEAD / pace : 0.0f;   // a target that stands still settles in the first round
	float t = flight(0);
	for (int i = 0; i < ROUNDS; ++i) {
		const float next = flight(t);
		const bool settled = std::fabs(next - t) <= close;
		t = next;
		if (settled) break;
		if (t > longest) return longest;
	}
	return t;
}

// ---- bombs (PARITY:BAL-BOMB) ----------------------------------------------------------------------------------------

// Where to release so that a bomb falling from pos with velocity vel under gravity g lands on target. The fall time
// t solves the height drop; the release point is the target minus the fall (vel t - g t^2 / 2). Empty with no real,
// non-negative fall time. As in the original, the vertical speed counts by its size only, so a diving carrier gets the
// fall time of a climbing one.
inline std::optional<Vec> BombDropPoint(const Vec& vel, float g, const Vec& target, const Vec& pos) {
	if (!(g > 0)) return std::nullopt;
	const float disc = vel.y * vel.y + 2 * g * (pos.y - target.y);
	if (disc < 0) return std::nullopt;
	const float up = std::fabs(vel.y), root = std::sqrt(disc);
	const float t = root > up ? (up + root) / g : (up - root) / g;   // the earliest time that is not negative
	if (!(t >= 0)) return std::nullopt;
	return Vec{target.x - vel.x * t, target.y - vel.y * t + 0.5f * g * t * t, target.z - vel.z * t};
}

// The velocity a bomb with a target leaves with: level, straight from the carrier to the aim point whatever the carrier's course, as
// fast as the carrier flies with its climb or dive counted in. The fall fitted at release (Core/Drop/DropFit.h) starts from no
// vertical speed, so a bomb that kept a dive came down short. PARITY: faf-re projectile/Projectile.cpp:485-518;
// lua/sim/weapons/DefaultProjectileWeapon.lua:215-223, 362-369. Right above the aim point: along the course; with no course: as it is
inline Vec BombLaunch(const Vec& vel, const Vec& from, const Vec& aim) {
	float x = aim.x - from.x, z = aim.z - from.z, flat = std::sqrt(x * x + z * z);
	if (!(flat > 1e-3f)) { x = vel.x; z = vel.z; flat = std::sqrt(x * x + z * z); }
	if (!(flat > 1e-4f)) return vel;
	const float k = std::sqrt(vel.x * vel.x + vel.y * vel.y + vel.z * vel.z) / flat;
	return Vec{x * k, 0, z * k};
}

// The original's release test. The carrier must fly at a quarter of its top air speed or more. Then the horizontal distance
// from the carrier to the release point decides: under the threshold, release. From one to two thresholds out, release only
// if the release point is already behind (its offset along the nose <= 0) and the target lies ahead by at least headingMin
// along the nose. The nose is a unit vector and the target offset is not normalised, so headingMin is a distance.
inline bool BombRelease(float speed, float maxAirSpeed, const Vec& plane, const Vec& nose, const std::optional<Vec>& drop,
		const Vec& target, float threshold, float headingMin) {
	if (!drop || speed < 0.25f * maxAirSpeed) return false;
	const float dx = drop->x - plane.x, dz = drop->z - plane.z;
	const float d = std::sqrt(dx * dx + dz * dz);
	if (d < threshold) return true;
	if (d >= 2 * threshold || dx * nose.x + dz * nose.z > 0) return false;
	return (target.x - plane.x) * nose.x + (target.z - plane.z) * nose.z >= headingMin;
}

} // namespace KT1::Core::Ballistics

#endif
