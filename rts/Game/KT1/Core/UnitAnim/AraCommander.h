/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// S37 parity with scripts/ara_cmd_x.lua: gait, weapon gates and frame deadlines.
#ifndef KT1_CORE_UNIT_ANIM_ARA_COMMANDER_H
#define KT1_CORE_UNIT_ANIM_ARA_COMMANDER_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>
#include <span>
#include <string_view>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/UnitScript/Shots.h"

namespace KT1::Core::UnitAnim::AraCommander {

constexpr float RADIANS = std::numbers::pi_v<float> / 180.0f;
// PARITY: URL0001_unit.bp:750-751: the gun turns down and up as far as straight (TurretPitch 0, TurretPitchRange 90). The
// ported script stopped at -5 and +20 degrees, so from its raised muzzle it never fired at a tank close in front (PRC-CMD-HIT-X).
constexpr float PITCH_MIN = -90.0f * RADIANS;
constexpr float PITCH_MAX = 90.0f * RADIANS;
constexpr float RECOIL_TIME = 0.35f;
constexpr int FLASH_MS = 80;
constexpr float REARM_S = 1.0f;   // DESIGN (ara_cmd_x.lua AimWeapon2): a gun not aimed for longer than this arms anew; as the other commanders (CommanderScript.cpp)
inline int RearmSteps() { return Rate::Steps(REARM_S); }

constexpr bool SelectNative(std::optional<std::string_view> option, bool marked, bool legacyBody)
{
	if (!option) return marked;
	// A marked package with no Lua body requires the native script.
	return *option == "1" || (marked && !legacyBody);
}

struct Key {
	float time;
	float value;
};

inline float Sample(std::span<const Key> keys, float time)
{
	if (time <= keys.front().time) return keys.front().value;
	const auto next = std::lower_bound(keys.begin() + 1, keys.end(), time,
		[](Key key, float t) { return key.time < t; });
	if (next == keys.end()) return keys.back().value;
	const Key a = *(next - 1), b = *next;
	const float f = (b.time > a.time) ? (time - a.time) / (b.time - a.time) : 0.0f;
	return a.value + (b.value - a.value) * f;
}

// the same, for tracks asked one after the other at one time: most of a clip's tracks have their keys at the same times, so the key found
// for the last one (`hint`) is tried first. Any hint gives Sample's result
inline float SampleNear(std::span<const Key> keys, float time, size_t& hint)
{
	if (time <= keys.front().time) return keys.front().value;
	if (hint == 0 || hint >= keys.size() || keys[hint].time < time || (hint > 1 && !(keys[hint - 1].time < time)))
		hint = std::lower_bound(keys.begin() + 1, keys.end(), time, [](Key key, float t) { return key.time < t; }) - keys.begin();
	if (hint >= keys.size()) return keys.back().value;
	const Key a = keys[hint - 1], b = keys[hint];
	const float f = (b.time > a.time) ? (time - a.time) / (b.time - a.time) : 0.0f;
	return a.value + (b.value - a.value) * f;
}

struct Gait {
	float walkPhase = 0.0f;
	float turnPhase = 0.0f;
	float walkWeight = 0.0f;
	float turnWeight = 0.0f;
	int lastHeading = 0;
	bool haveHeading = false;
};

template<class A> void Walk(A& a, Gait& s) { a.F(s.walkPhase); a.F(s.turnPhase); a.F(s.walkWeight); a.F(s.turnWeight); a.I(s.lastHeading); a.B(s.haveHeading); }

struct Pose {
	float phase;
	float weight;
	bool turn;
};

inline Pose StepGait(Gait& s, bool moving, float speed, int heading, int fps, float walkSeconds, float turnSeconds,
                     float stride = 0, float turnAngle = 0)
{
	// Legacy clip basis from the released Arachnid model (elmos/s, radians/s, sim frames).
	constexpr float CLIP_SPEED = 3.0f;
	constexpr float CLIP_TURN = 26.7f * RADIANS;
	constexpr float RAMP = 1.0f / 8.0f;
	const int delta = ((heading - s.lastHeading + 32768) & 65535) - 32768;
	const float dh = s.haveHeading ? std::abs(delta) * (2.0f * std::numbers::pi_v<float> / 65536.0f) * fps : 0.0f;
	s.lastHeading = heading;
	s.haveHeading = true;

	const float speedPerSecond = speed * fps;
	const bool walking = moving && speedPerSecond > 0.05f;
	const bool turning = !walking && dh > 0.01f;
	const float walk = s.walkPhase + (stride > 0 ? speed * walkSeconds / stride : speedPerSecond / CLIP_SPEED / fps);
	const float turn = s.turnPhase + (turnAngle > 0 ? (delta < 0 ? -dh : dh) * turnSeconds / (fps * turnAngle) : dh / CLIP_TURN / fps);
	// Lua's % uses floor division, which also agrees at exact cycle boundaries.
	s.walkPhase = walk - std::floor(walk / walkSeconds) * walkSeconds;
	s.turnPhase = turn - std::floor(turn / turnSeconds) * turnSeconds;
	s.walkWeight = std::clamp(s.walkWeight + (walking ? RAMP : -RAMP), 0.0f, 1.0f);
	s.turnWeight = std::clamp(s.turnWeight + (turning ? RAMP : -RAMP), 0.0f, 1.0f);
	if (s.turnWeight > s.walkWeight) return {s.turnPhase, s.turnWeight, true};
	return {s.walkPhase, s.walkWeight, false};
}

// How far one turn cycle goes round, radians, when it is played in its own length at the unit's full turn rate (`turnRate`: heading
// units a step), as the Grey and Hadean commanders' turns are (Rules/UnitScript/ClipWalk.cpp)
inline float TurnCycle(float turnRate, int fps, float turnSeconds)
{
	constexpr float CIRCLE = 2.0f * std::numbers::pi_v<float> / 65536.0f;
	return std::max(1.0f, turnRate) * CIRCLE * fps * turnSeconds;
}

// Water is not asked here: the gun aims in it, and CWeapon::CanFire holds the shot while its muzzle is under (PARITY:faf-re UnitWeapon.cpp:3099-3110)
struct GunInput {
	bool working = false;
	bool manualFire = false;
	bool arriving = false;
	bool holdFire = false;
};

enum class GunAim { Aim, TrackWork, Reject };

inline bool Working(bool building, bool moving, bool workCommand)
{
	return building || (!moving && workCommand);
}

inline GunAim AimGun(GunInput in)
{
	if (in.working) return GunAim::TrackWork;
	if (in.manualFire || in.arriving) return GunAim::Reject;
	return GunAim::Aim;
}

inline bool BlockGun(GunInput in, bool hasTarget, float dx, float dz, float minRange, float maxRange)
{
	if (in.holdFire || AimGun(in) != GunAim::Aim) return true;
	if (!hasTarget) return false;
	const float distance = std::sqrt(dx * dx + dz * dz);
	return !(distance >= minRange && distance <= maxRange);
}

// PARITY: URL0001_unit.bp:830, 906: its special shot turns up and down faster than the other command units', whose value the config shares
constexpr float ShotPitchRate(std::optional<float> own, float shared) { return own.value_or(shared); }

inline float BarrelPitch(float pitch) { return -std::clamp(pitch, PITCH_MIN, PITCH_MAX); }
inline bool GunPitchReady(float pitch)
{
	// Legacy model-limit tolerance for the regular gun only.
	return pitch >= PITCH_MIN - 1e-3f && pitch <= PITCH_MAX + 1e-3f;
}

struct ShotInput {
	float energy = 0.0f;
	bool building = false;
	bool upgrading = false;
	bool submerged = false;
	bool arriving = false;
};

struct Charge {
	int armedAt = -1;
	int lastAim = -1;
};

// What a save keeps of the charge, as sim frames.
template<class A> void Walk(A& a, Charge& s) { a.I(s.armedAt); a.I(s.lastAim); }

inline bool ShotAllowed(ShotInput in, float minEnergy)
{
	return !(in.energy < minEnergy || in.building || in.upgrading || in.submerged || in.arriving);
}

inline bool AimShot(Charge& s, ShotInput in, float minEnergy, int frame, int rearmGapFrames)
{
	// PARITY (OverchargeWeapon.lua:97-112,171-206): with too little energy the gun still aims, and nothing arms. The order's one try
	// on target needs the finished aim to use it up (Commander::ShotFrame); BlockShot keeps the shot back
	const bool shortOfEnergy = in.energy < minEnergy;
	in.energy = minEnergy;
	if (!ShotAllowed(in, minEnergy)) return false;
	if (shortOfEnergy) return true;
	if (s.armedAt < 0 || frame - s.lastAim > rearmGapFrames) s.armedAt = frame;
	s.lastAim = frame;
	return true;
}

inline bool BlockShot(Charge s, ShotInput in, float minEnergy, int frame, int delay)
{
	return (s.armedAt >= 0 && frame - s.armedAt < delay) || !ShotAllowed(in, minEnergy);
}

// Matches the base Lua unit-script Sleep conversion, using the integer sim-frame milliseconds.
inline int SleepFrames(int ms, int fps)
{
	return std::max(1, ms / (1000 / fps));
}

inline int DeathMillis(float wait, float variation, float roll)
{
	return static_cast<int>(std::floor((wait + roll * variation) * 1000.0f));
}

// The chest beam of the upgrade: a mount of its own on the torso, so it turns while the gun aims elsewhere, and a target
// outside its arc is not fired at until the torso comes round. Angles are radians, yaw is from the torso's own heading.
constexpr float LASER_YAW_HALF = 30 * RADIANS;     // PARITY: TurretYawRange
constexpr float LASER_PITCH_HALF = 80 * RADIANS;   // PARITY: TurretPitchRange
constexpr float LASER_YAW_RATE = 110 * RADIANS;    // PARITY: TurretYawSpeed, a second
constexpr float LASER_PITCH_RATE = 90 * RADIANS;   // PARITY: TurretPitchSpeed, a second
constexpr float LASER_TOLERANCE_DEG = 1;           // PARITY: FiringTolerance

struct Mount {
	float yaw = 0;
	float pitch = 0;
};

// the mount one frame on, toward a target at `heading` from the hull and `pitch`, the torso being at `torso`
inline Mount StepLaser(Mount m, float heading, float pitch, float torso, int fps)
{
	namespace US = KT1::Core::UnitScript;
	const float yaw = std::clamp(US::WrapAngle(heading - torso), -LASER_YAW_HALF, LASER_YAW_HALF);
	// inside its arc a mount never turns through the back, so the step is a plain difference
	m.yaw += std::clamp(yaw - m.yaw, -LASER_YAW_RATE / fps, LASER_YAW_RATE / fps);
	const float up = std::clamp(pitch, -LASER_PITCH_HALF, LASER_PITCH_HALF);
	m.pitch += std::clamp(up - m.pitch, -LASER_PITCH_RATE / fps, LASER_PITCH_RATE / fps);
	return m;
}

inline bool LaserReady(Mount m, float heading, float pitch, float torso)
{
	return KT1::Core::UnitScript::OnAim(m.yaw, heading - torso, m.pitch, pitch, LASER_TOLERANCE_DEG * RADIANS);
}

inline float RecoilDistance(int weapon)
{
	return (weapon == 1) ? 1.08f : 0.54f;
}

} // namespace KT1::Core::UnitAnim::AraCommander

#endif
