/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core (LUA-FREE S22): the flight arithmetic of cmb_projectiles.lua (REQ CMB-005 v2, v3 guidance;
// CMB-014 v2 shells; CMB-016 v2 R1 the pass corridor; CMB-021 v1 lead; CMB-022 v2 R8 dropped torpedoes), in elmos and
// steps, in the Lua number type (float). No engine include. Random draws are passed in (the adapter draws the synced
// generator in the Lua's order: C-PRJ-5).

#ifndef KT1_CORE_PROJECTILES_PROJECTILEMATH_H
#define KT1_CORE_PROJECTILES_PROJECTILEMATH_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "Ballistic.h"

namespace KT1::Core::Projectiles {

struct V3 { float x = 0, y = 0, z = 0; };

// Use the same timer conversion for definitions and script overrides. Compare the
// half-step boundary in seconds: 1.05f * 30 lands just below the tie at 31.5.
inline int32_t ZigIntervalSteps(float seconds, int32_t stepsPerSecond) {
	if (!(seconds > 0) || stepsPerSecond <= 0) return 0;
	const float rate = static_cast<float>(stepsPerSecond);
	const float steps = seconds * rate;
	if (steps >= static_cast<float>(INT32_MAX)) return INT32_MAX;
	const int32_t whole = static_cast<int32_t>(steps);
	return std::max(1, whole + (seconds >= (static_cast<float>(whole) + 0.5f) / rate ? 1 : 0));
}

// the engine's trig (streflop), as the Lua's math library; tests give their own
struct Trig {
	float (*sin)(float) = nullptr;
	float (*cos)(float) = nullptr;
	float (*acos)(float) = nullptr;
	float (*atan)(float) = nullptr;
	float (*pow)(float, float) = nullptr;
	float pi = 0;
	float (*log)(float) = nullptr;   // natural; only a shot with firing randomness reads it
};

// ShellLead: one step of lead (CMB-021 v1 R1, R2): the flight time to the target's place now times its velocity.
// flight(R) gives steps for a horizontal distance R, or false out of reach (the aim stays where the target is)
template<class Flight>
V3 ShellLead(const V3& tvel, float px, float pz, const V3& target, Flight&& flight) {
	if (tvel.x == 0 && tvel.z == 0) return target;
	V3 a = target;
	const float dx = a.x - px, dz = a.z - pz;
	float tf = 0;
	if (flight(std::sqrt(dx * dx + dz * dz), tf)) { a.x = target.x + tvel.x * tf; a.z = target.z + tvel.z * tf; }
	return a;
}

// GuidedLead (DS-000165, PARITY): where a guided shot at `from` steers for a moving target. Two passes at its top speed (elmos a
// step): the second takes the flight time to the first's place; both move the target from where it is now
inline V3 GuidedLead(const V3& from, const V3& target, const V3& tvel, float topSpeed) {
	if (!(topSpeed > 0) || (tvel.x == 0 && tvel.y == 0 && tvel.z == 0)) return target;
	V3 a = target;
	for (int pass = 0; pass < 2; ++pass) {
		const float dx = a.x - from.x, dy = a.y - from.y, dz = a.z - from.z;
		const float t = std::sqrt(dx * dx + dy * dy + dz * dz) / topSpeed;
		a = V3{target.x + tvel.x * t, target.y + tvel.y * t, target.z + tvel.z * t};
	}
	return a;
}

// LowArc: the low-arc launch at speed v under gravity g from p to a: elevation, horizontal distance, direction
struct Arc { bool ok = false; float theta = 0, R = 0, hx = 0, hz = 0; };
Arc LowArc(const Trig& trig, float v, float g, const V3& p, const V3& a);

// A high shell's launch (CMB-014 v4 R2, PARITY:BAL-ARC, BAL-MV, BAL-LEAD): the weapon's own speed is given and the angle solved.
// The short-shot speed (ShortShotSpeed) is in Ballistic.h.
// ArcPitch: the elevation (radians) that carries a shot of speed v a horizontal distance d and a height dy under gravity g; high
// takes the steeper of the two. Empty: no arc gets there
std::optional<float> ArcPitch(const Trig& trig, float v, float g, float d, float dy, bool high);

struct ShellAim {
	bool ok = false;        // false: no arc reaches
	V3 point;               // the aim point, led
	float pitch = 0;        // radians
	float hx = 0, hz = 1;   // the horizontal direction
};
// AimHighShell: from `from` at a target moving at tvel (zero: no lead), at the short-shot speed for where the target is now.
// The flight time and the target's place then are found in turn until the time changes by at most tolSteps, 10 rounds at most
ShellAim AimHighShell(const Trig& trig, const V3& from, const V3& target, const V3& tvel, float v, float reduceDist, float g,
	float tolSteps);

// two independent standard normal draws by the polar method. uniform() gives [0, 1); pairs outside the unit circle are redrawn
struct NormalPair { float first = 0, second = 0; };
template<class Uniform>
NormalPair DrawNormals(const Trig& trig, Uniform&& uniform) {
	float a, b, s;
	do {
		a = 2 * uniform() - 1;
		b = 2 * uniform() - 1;
		s = a * a + b * b;
	} while (s >= 1 || s == 0);
	const float m = std::sqrt(-2 * trig.log(s) / s);
	return {a * m, b * m};
}
// PARITY:BAL-MV, MuzzleVelocityRandom: the shot's own launch speed, v and one normal draw of deviation sd. Nothing is drawn for sd 0
template<class Uniform>
float DrawSpeed(const Trig& trig, float v, float sd, Uniform&& uniform) {
	return sd > 0 ? std::max(1e-6f, v + DrawNormals(trig, uniform).first * sd) : v;
}
// DS-000166 (PARITY:BAL-FR, CMB-014 R3): velocity v turned by pitch (up) and then heading (sideways), radians, both in the
// shot's own frame: a steep shell's sideways error is an angle at the shell, not a turn of its compass heading. Speed kept
V3 JitterLaunch(const Trig& trig, const V3& v, float pitch, float heading);

// CMB-005 R4, PARITY:BAL-TRACK: turn unit vector v towards unit vector t by exactly maxA radians, or onto t when it is nearer
V3 Rotate(const Trig& trig, const V3& v, const V3& t, float maxA);

// PARITY:BAL-TRACK: the share of its speed a shot that speeds up keeps when a step turns it from a to b (unit vectors). The
// original keeps only the part of a tick's old velocity along the new nose (the cosine of that tick's turn), so stepsPerTick
// equal steps multiply to one of its ticks
float TurnKeep(const Trig& trig, const V3& a, const V3& b, int32_t stepsPerTick);

// PARITY:BAL-WATER, a guided shot kept under water, all unit vectors. LevelIfBehind: an aim direction u behind the nose loses its
// vertical part, so the shot comes round level. FlattenUnderSurface: at height y (elmos, below 0), a nose that would reach the
// surface within one map unit (mu elmos) has its rise cut by the share of that unit left
constexpr float UNDER_HOLD_MU = 0.01f;   // PARITY:BAL-WATER: it is never closer to the surface than this
V3 LevelIfBehind(const V3& dir, const V3& u);
V3 FlattenUnderSurface(const V3& dir, float y, float mu);

// CMB-022 v2 R8: a dropped torpedo's speed: the air speed falls to 0 over entryStopTicks, then the ramp
// ([ticks, map units a second] points, interpolated; the last holds), capped at topSpeed (elmos a step)
float TorpSpeed(float ticks, float airSpeed, float entryStopTicks, const std::vector<std::pair<float, float>>& ramp,
	float elmosPerMu, int32_t stepsPerSecond, float topSpeed);

// CMB-005 R2: the zigzag offset's scale near the aim point
inline int32_t StepsOf(float seconds, float rate) { return seconds > 0 ? static_cast<int32_t>(seconds * rate + 0.5f) : 0; }
float ZigScale(float zig, float dist);

// PARITY: how long a shot lives on once its target is gone (DS-000247), in steps; 0: it flies out its own life.
// `named`: the time its def names, in seconds; below 0: none named.
struct LostRule {
	bool tracks = false;         // it steers at a unit; an aim at the ground is never lost
	bool stops = false;          // it slows to a stop instead
	bool ownCountdown = false;   // it explodes on its own countdown whatever its target does
	bool waterDrop = false;      // a dropped torpedo does not track in the original, so it never learns of the loss
	bool splits = false;         // a dropped torpedo that splits: its children do track
	float named = -1;
};
inline int32_t LostLifeSteps(const LostRule& r, float rate) {
	constexpr float LOST_LIFE = 0.5f;   // PARITY: Projectile.lua RetargetThread, seconds
	if (!r.tracks || r.stops || r.ownCountdown) return 0;
	if (r.named >= 0) return std::max(1, StepsOf(r.named, rate));
	return r.waterDrop && !r.splits ? 0 : StepsOf(LOST_LIFE, rate);
}

// CMB-016 v2 R1: does unit u at (x, z), radius r, stand on the line from o to t (the pass corridor test)
bool OnCorridor(float ox, float oz, float tx, float tz, float x, float z, float radius);

// the pass corridor's collision rule (Refresh): a unit is non-collidable while shots pass it and none is aimed at it
bool WantCollide(int32_t passes, int32_t pins);

// PARITY:BAL-ZIGZAG, faf-re projectile/Projectile.cpp:1258-1316: a weaving shot steers at a point `ahead` (one second of its top speed) from it
// on the line to its aim, moved by its offset, so the weave is as wide far out as near; within `zig` of the aim it narrows with the distance.
// The offset takes that point no lower than floor(x, z) at its own place (the surface and its clearance), unless the line itself is lower.
// Without a weave it steers straight at its aim.
template<class F> V3 WeavePoint(const V3& at, const V3& aim, const V3& off, float zig, float ahead, F floor) {
	const V3 to{aim.x - at.x, aim.y - at.y, aim.z - at.z};
	const float away = std::sqrt(to.x * to.x + to.y * to.y + to.z * to.z);
	if (!(zig > 0) || !(away > 0)) return aim;
	const float k = ahead / away, s = ZigScale(zig, away), line = at.y + to.y * k;
	const float x = at.x + to.x * k + off.x * s, z = at.z + to.z * k + off.z * s;
	return {x, std::max(line + off.y * s, std::min(line, floor(x, z))), z};
}

} // namespace KT1::Core::Projectiles

#endif
