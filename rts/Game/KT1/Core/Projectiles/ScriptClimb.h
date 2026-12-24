/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core: the legs of a missile whose original has a flight script (CO3, pr-combat-13): it leaves as launched, climbs to a
// height set by the distance, glides down on one even turn, and turns harder at the end. Each missile draws its own launch and climb.
// PARITY:faf lua/sim/projectiles/components/TacticalMissileComponent.lua, SemiBallisticComponent.lua. No engine include.

#ifndef KT1_CORE_PROJECTILES_SCRIPTCLIMB_H
#define KT1_CORE_PROJECTILES_SCRIPTCLIMB_H

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "Game/KT1/Core/Projectiles/ProjectileMath.h"

namespace KT1::Core::Projectiles {

struct Drawn { float value = 0, range = 0; };   // the script's number, and its ...Range to either side

// The script's own fields, in elmos, radians and steps. `ticks` stays in the original's ticks (0.1 s)
struct Climb {
	bool on = false;
	Drawn ticks{2, 0};    // LaunchTicks
	Drawn turn;           // LaunchTurnRate, radians a step
	Drawn ratio{5, 0};    // HeightDistanceFactor
	Drawn least;          // MinHeight, elmos
	Drawn angle;          // FinalBoostAngle, radians above level
};

enum class Leg : int32_t { None, Launch, Boost, Ramp, Glide, End, Late };

constexpr float CLIMB_CLEAR_MU = 0.5f;         // PARITY:faf-re projectile/Projectile.cpp:1258-1316
constexpr float CLIMB_END_SHARE = 0.25f;       // PARITY:faf TerminalTimeFactor
constexpr float CLIMB_END_TURN = 0.6f;         // PARITY:faf: the last part turns 1 + this x weave times as fast
constexpr float CLIMB_LATE_TURN[] = {40, 30, 20, 10};   // PARITY:faf degrees a second, once it should have hit; KT1 lint: allow frame-literal degrees
constexpr int32_t CLIMB_LATE_WAIT = 6;         // PARITY:faf ticks
struct Ramp { float over; int32_t count, wait; float turn; };
constexpr Ramp CLIMB_RAMPS[] = {{4, 10, 4, 5}, {2, 5, 4, 10}, {1, 5, 2, 10}};   // PARITY:faf glide left (s), steps, ticks, degrees a second more each
constexpr float CLIMB_NO_RAMP = 50;            // PARITY:faf degrees a second, for a shorter glide

// PARITY:faf-re: WaitTicks(n) lasts n - 1 ticks, one at least
inline int32_t WaitSteps(float ticks, int32_t stepsPerTick) { return std::max(1, static_cast<int32_t>(ticks) - 1) * stepsPerTick; }

// PARITY:faf TurnRateFromAngleAndHeight: from `now` to `end` (radians above level) by the time it has risen `rise` at its top speed.
// Returns the turn (radians a step); `steps`: how long that takes
inline float BoostTurn(const Trig& trig, float now, float end, float rise, float top, float& steps) {
	constexpr float LEAST = 1e-4f;   // DESIGN: no division by 0
	const float by = end - now;
	const float up = top * (std::fabs(by) > LEAST ? (trig.cos(now) - trig.cos(end)) / by : trig.sin(end));
	steps = up > LEAST ? rise / up : 0;
	return steps > 0 ? std::fabs(by) / steps : 0;
}

// PARITY:faf TurnRateFromDistance, AverageSpeedOverDistance: the circle's arc from the heading `dir` (unit) to a point `to` away.
// Returns the turn (radians a step); `steps`: the time it takes at `speed`, gaining `accel` a step up to `top`
inline float GlideTurn(const Trig& trig, const V3& dir, const V3& to, float speed, float accel, float top, float& steps) {
	constexpr float LEAST = 1e-4f, NEAR_TOP = 0.95f;   // DESIGN: no division by 0; PARITY:faf: from here on it counts as at its top speed
	const float away = std::max(LEAST, std::sqrt(to.x * to.x + to.y * to.y + to.z * to.z));
	const float off = trig.acos(std::clamp((dir.x * to.x + dir.y * to.y + dir.z * to.z) / away, -1.0f, 1.0f));
	const float side = trig.sin(off);
	const float arc = side > LEAST ? off * away / side : away;
	float mean = top;
	if (speed < top * NEAR_TOP && accel > 0) {
		const float run = (top * top - speed * speed) / (2 * accel);   // DESIGN: kinematics
		mean = arc < run ? (speed + std::sqrt(2 * accel * arc + speed * speed)) / 2   // DESIGN: kinematics
			: ((top + speed) / 2 * run + top * (arc - run)) / arc;   // DESIGN: kinematics
	}
	steps = arc / std::max(LEAST, mean);
	return 2 * off / std::max(LEAST, steps);
}

// PARITY:faf-re projectile/Projectile.cpp:1258-1316: a weaving shot steers at a point one second of its top speed ahead on the line to its aim,
// moved by its offset, so the weave is as wide far out as near. That point is not under the ground or the water unless the line itself is.
// Without a weave it steers straight at its aim. `floor(x, z)`: the surface there and the clearance
template<class F> V3 ScriptWeave(const V3& at, const V3& aim, const V3& off, float zig, float ahead, F floor) {
	const V3 to{aim.x - at.x, aim.y - at.y, aim.z - at.z};
	const float away = std::sqrt(to.x * to.x + to.y * to.y + to.z * to.z);
	if (zig <= 0 || !(away > 0)) return aim;
	const float k = ahead / away, s = std::min(away / zig, 1.0f), line = at.y + to.y * k;
	V3 p{at.x + to.x * k + off.x * s, line + off.y * s, at.z + to.z * k + off.z * s};
	p.y = std::max(p.y, std::min(line, floor(p.x, p.z)));
	return p;
}

} // namespace KT1::Core::Projectiles

#endif
