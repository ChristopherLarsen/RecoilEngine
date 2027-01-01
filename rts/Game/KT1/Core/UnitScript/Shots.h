/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript core: the shot rules of the combat script (scripts/m3_unit.lua Block, pm/aim.lua BlockShot and FireWeapon).
// No engine include. The world gives the charge look, the energy and the clock (frames at fps a second).

#ifndef KT1_CORE_UNITSCRIPT_SHOTS_H
#define KT1_CORE_UNITSCRIPT_SHOTS_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Common/PerStep.h"
#include "Game/KT1/Core/Common/Rate.h"

namespace KT1::Core::UnitScript {

constexpr int NO_TARGET = -1;   // a ground point, or none
constexpr int UNSET = -1;       // no frame yet

// a weapon's fixed values
struct ShotDef {
	float charge = 0;       // m3: charge_time + muzzle_charge_delay, seconds (CMB-001 R3, R3b)
	float aimCharge = 0;    // aim.lua: charge_time, seconds
	float muzzle = 0;       // muzzle_charge_delay, seconds: the part of charge that the original's fire call has already begun
	float cost = 0;         // shot_cost_energy
	float pulse = 0;        // beam_on_time or beam_duration, seconds
	float period = 0;       // beam_period, seconds
	float clock = 0;        // fire_period, seconds: the original fire clock's turn
	bool energyFirst = false;   // the charge is a muzzle charge alone: the energy is asked for before it
	bool again = false;     // the charge repeats before every salvo (SPC-015)
	bool keepCharge = false;   // the parity set: a charge outlives a change of target, a lost target is LoseTarget's; false: as before, one target, one charge
	bool unpack = false;
	bool unpacksMoving = false;   // PARITY: WeaponUnpacks without NeedUnpack (DALK003, DSLK004): deploys, fires on the move
	// anim-unpack-times: the original's per-weapon unpack (the unpack clip over its rate) and repack timeout
	float unpackS = 0.4f;   // DESIGN: aim.lua DEPLOY_S, kept for a weapon without customParams unpack_s
	float repackS = 8;      // DESIGN: aim.lua PACK_AFTER, kept for a weapon without customParams repack_s
};

// what it keeps between calls
struct ShotState {
	int32_t chargeTarget = NO_TARGET, readyAt = UNSET;
	bool windSent = false;
	int32_t cycle = UNSET;       // the frame a pulsed beam last left
	int32_t waitUntil = UNSET;   // a refused shot: not asked again before this frame
	int32_t pulseTarget = NO_TARGET;   // not read any more; saved games hold it
	int32_t cstart = UNSET, ctarget = NO_TARGET, cseen = UNSET;   // aim.lua: the charge the probes and the glow show
	float deploy = 0;                                                // aim.lua R7: 0 packed, 1 ready
	int32_t shots = 0;       // fired so far, the one leaving now included
	int32_t shotFrame = UNSET;   // the frame the last one left; not saved, only that frame reads it
	int32_t pellet = 0;          // the projectile of that shot leaving now, from 0; as shotFrame, not saved
};

struct ShotWorld {
	virtual ~ShotWorld() = default;
	virtual bool HasCharge() = 0;             // the charge rule runs (GG.Charge)
	virtual void Wind(float progress) = 0;    // look only
	virtual bool Ready() = 0;                 // the shot's energy is complete; asks only, takes nothing
	virtual bool Fire() = 0;                  // ECO-018 R3: the shot's energy is complete
	virtual bool Pay(float energy) = 0;       // without the charge rule: at once from the store
	virtual float Speed() { return 1; }       // the unit's reload speed (adjacency)
};

// 06-019: a weapon that must unpack fires only from a unit standing still
constexpr float STILL_SPEED = 0.01f;   // PLACEHOLDER: elmos per step of 30 a second below which a unit counts as standing
inline bool NeedsStill(const ShotDef& d) { return d.unpack && !d.unpacksMoving; }
inline bool MoveBlocks(bool needStill, float speed) { return needStill && speed > Rate::Speed30(STILL_SPEED); }   // PARITY:faf-re UnitWeapon::CanFire (unit NeedUnpack and not immobile)

// ORD-002 R4: hold fire stops a weapon, also on an attack order. DS-000074: a weapon fired by its own order (the command
// unit's special shot, a launcher's) goes whatever the fire state (PARITY:faf-re CFireWeaponTask.cpp:230-232 returns for ManualFire
// before the fire state's test at :242; the order's own task asks none, CUnitAttackTargetTask.cpp:1380-1381)
inline bool FireHeld(bool holdFire, bool exempt, bool manual) { return holdFire && !exempt && !manual; }

// A diving boat's surface guns (customParams supcom_surface_guns) are off from the dive order until it is fully up.
// PARITY: units/XSS0201/XSS0201_script.lua OnMotionVertEventChange; its torpedo weapons stay on
inline bool DiveHeld(bool surfaceGuns, bool firesSubmersed, bool belowSurface) { return surfaceGuns && !firesSubmersed && belowSurface; }

// DS-000080, CMB-003 R4: the horizontal offset to the aim point, a unit or a ground point, lies inside the minimum range
inline bool TooClose(float rangeMin, float dx, float dz) { return rangeMin > 0 && dx * dx + dz * dz < rangeMin * rangeMin; }

// aim.lua R7: one tick of a weapon's unpack. It opens over unpackS while wanted and closes over the same time once
// not; an unpack time of 0 opens and closes at once.
inline float DeployStep(float deploy, bool want, float dt, float unpackS) {
	if (unpackS <= 0) return want ? 1.0f : 0.0f;
	return want ? std::min(1.0f, deploy + dt / unpackS) : std::max(0.0f, deploy - dt / unpackS);
}

// PARITY: the original's fire clock, 10 / RateOfFire steps, goes to the nearest step, a half to the even one: 12.5 is 12, 2.5 is 2
// (lua/ui/game/unitviewDetail.lua:625, engine/Core.lua:268-274; CMB-001 v4 R1)
inline int NearestEven(float steps) {
	constexpr float HALF = 0.5f, SLACK = 1e-4f;   // DESIGN: a half within float rounding
	const float whole = std::floor(steps), part = steps - whole;
	const int down = static_cast<int>(whole);
	const bool up = std::abs(part - HALF) < SLACK ? down % 2 != 0 : part > HALF;
	return down + (up ? 1 : 0);
}

// a time in whole frames. At 30 frames a second a half goes up, as the Lua had it; else as the fire clock (SIM-10HZ C1)
inline int Frames(float seconds, int fps) {
	if (fps != PerStep::SET_AT) return NearestEven(seconds * fps);
	return static_cast<int>(std::floor(seconds * fps + 0.5f));   // DESIGN: half up
}

// A repack timeout of 0 still holds the weapon open through the tick it aimed in, or it would never deploy.
// The engine aims again only every reaimFrames while it holds a target, so a shorter timeout holds over that gap too:
// PARITY: the original's WeaponRepackTimeout runs from the loss of the target, not from the last aim.
inline int RepackFrames(float repackS, float dt, int fps, int reaimFrames = 0) { return std::max(Frames(repackS, fps), reaimFrames + Frames(dt, fps) + 1); }

// A weapon's period in whole frames, for the simulated timer and the script clock alike. At 30 frames a second as it always was:
// a half goes up, and a definition without a period keeps the engine's cut (SIM-10HZ C1)
inline int PeriodFrames(float ticks, bool scripted, int fps) {
	if (fps != PerStep::SET_AT) return std::max(1, NearestEven(ticks));
	return std::max(1, static_cast<int>(ticks + (scripted ? 0.5f : 0.0f)));
}

// the frames from a shot to the next at the unit's reload speed (CWeapon::UpdateFire). At 30 a fraction is cut
inline int LiveReload(int baseFrames, float speed, int fps) {
	const float frames = baseFrames / speed;
	return fps != PerStep::SET_AT ? std::max(1, NearestEven(frames)) : static_cast<int>(frames);
}

// The live deadline uses the unit's reload speed.
// Base time alone makes an accelerated clock start partway through its bar.
inline bool ReloadProgress(int remaining, int baseFrames, float speed, float& done, int fps) {
	if (remaining <= 0 || baseFrames <= 0 || !(speed > 0.0f)) return false;
	const float duration = std::max(1.0f, static_cast<float>(LiveReload(baseFrames, speed, fps)));
	done = std::clamp(1.0f - static_cast<float>(remaining) / duration, 0.0f, 1.0f);
	return true;
}

// a time of the weapon's in frames, as its reload runs (CWeapon::UpdateFire)
inline int ClockFrames(float seconds, int fps, float speed) {
	return std::max(1, LiveReload(PeriodFrames(seconds * fps, true, fps), speed > 0 ? speed : 1.0f, fps));
}

// m3_unit.lua Block after the hold fire and minimum range tests; true: no shot
inline bool Block(const ShotDef& d, ShotState& s, int target, int f, int fps, ShotWorld& w) {
	if (d.charge > 0) {
		const int wait = Frames(d.charge, fps);
		// PARITY:lua DefaultProjectileWeapon.lua 939-943, 1067-1075: the fire call is turned down while the energy is not complete, and only an
		// accepted one goes on to the muzzle charge. The energy is used as the shot leaves (1152). (A rack charge, 833-852, runs before the call.)
		if (d.energyFirst && d.cost > 0 && w.HasCharge() && ((!d.keepCharge && s.chargeTarget != target) || s.readyAt == UNSET)) {
			s.readyAt = UNSET;   // not charging, so not Busy
			if (f < s.waitUntil) return true;
			if (!w.Ready()) {
				if (d.clock > 0) s.waitUntil = f + ClockFrames(d.clock, fps, w.Speed());
				return true;
			}
		}
		// PARITY:faf-re UnitWeapon::SetTarget: another target calls neither OnLostTarget nor OnGotTarget, so the charge runs on
		if ((!d.keepCharge && s.chargeTarget != target) || s.readyAt == UNSET) { s.chargeTarget = target; s.readyAt = f + wait; s.windSent = false; }
		if (f < s.readyAt) {
			if (w.HasCharge()) w.Wind(1 - float(s.readyAt - f) / std::max(1, wait));
			return true;
		}
		if (w.HasCharge() && !s.windSent) { s.windSent = true; w.Wind(1); }
	}
	// CMB-013 R4: a pulsed beam is on for the pulse once a period, and pays once for it
	// PARITY:RE CFireWeaponTask::Execute: the fire clock runs from the shot that left. A beam that another weapon's salvo held up (the
	// unit's Busy flag) fires as soon as it may and counts its period from there. The clock belongs to the weapon: a new target does not
	// restart it (UnitWeapon::SetTarget only wakes the task), and a burning beam turns to it
	if (d.pulse > 0 && s.cycle != UNSET && f - s.cycle < ClockFrames(d.period, fps, w.Speed())) {
		constexpr float SLACK = 1e-6f;   // DESIGN: m3_unit.lua's rounding slack
		return f - s.cycle >= d.pulse * fps - SLACK;
	}
	if (d.cost > 0) {
		// PARITY:RE CFireWeaponTask::Execute sets the clock after every UnitWeapon::Fire, also when the script's OnFire turns the call down
		// because the energy is not complete: a refused shot costs a whole turn of the clock. A gun that waits for energy is not Busy
		if (f < s.waitUntil) return true;
		if (!(w.HasCharge() ? w.Fire() : w.Pay(d.cost))) {
			if (d.clock > 0) s.waitUntil = f + ClockFrames(d.clock, fps, w.Speed());
			return true;
		}
	}
	if (d.pulse > 0) s.cycle = f;
	return false;
}

// PARITY:lua DefaultProjectileWeapon (RackSalvoReloadState and IdleState go back to RackSalvoChargeState): every
// weapon with a charge charges again before each salvo, not only an experimental's; the rack reload and the
// rate of fire run first, so a cycle is the reload plus the charge
inline bool ChargeEverySalvo(float charge) { return charge > 0; }

// m3_unit.lua BlockShot around it: the salvo goes, so the next one charges again
inline bool BlockSalvo(const ShotDef& d, ShotState& s, int target, int f, int fps, ShotWorld& w) {
	const bool blocked = Block(d, s, target, f, fps, w);
	if (!blocked && d.charge > 0 && d.again) s.readyAt = UNSET;
	return blocked;
}

// Called every frame a weapon has no target. Returns the first frame at which it may begin to charge again, or UNSET when
// nothing holds it. reload: the frames from a shot to the next charge.
// PARITY:lua DefaultProjectileWeapon OnLostTarget: a rack charge goes back to idle and the next target charges anew; a
// muzzle charge of more than half a second is dropped, and a shorter one runs on and its shot leaves without a target.
// PARITY:faf-re CFireWeaponTask: the fire call takes the period when the muzzle charge begins, so a dropped or unaimed shot
// costs the whole cycle. DESIGN: the unaimed shot itself is not shown, the engine fires at a target only.
// looked: the gun has looked for a target since. PARITY:faf-re CAcquireTargetTask.cpp:360-372: OnLostTarget comes with that look, not
// before, so until then any charge runs on, and a target the look finds gets the shot in time (Targeting/TargetPick.h LossUnseen)
inline int LoseTarget(const ShotDef& d, ShotState& s, int f, int reload, int fps, bool looked = true) {
	constexpr float RUNS_ON = 0.5f;   // PARITY:lua DefaultProjectileWeapon RackSalvoFiringState.OnLostTarget
	if (!d.keepCharge || d.charge <= 0 || !d.again || s.readyAt == UNSET) return UNSET;
	if (!looked && d.muzzle <= 0) return UNSET;   // a rack charge waits ready
	if (f < s.readyAt && (!looked || (d.muzzle > 0 && d.muzzle <= RUNS_ON))) return UNSET;
	const int ready = s.readyAt;
	s.readyAt = UNSET;
	s.cstart = UNSET;
	return d.muzzle > 0 && f >= ready - Frames(d.muzzle, fps) ? ready + reload : UNSET;
}

// The frames from a shot to the next charge, for one shot a cycle with a muzzle charge, when a rate bonus leaves this share of the
// period. PARITY:lua Buff.lua RateOfFire changes the rate alone, the charge stays; PARITY:faf-re CFireWeaponTask.cpp 40-47: the
// period is the nearest step of 0.1 s, a half the even one, and the weapon fires on the first step past its charge
inline int ChargedReload(float periodS, float chargeS, float share, int fps) {
	constexpr float STEPS = 10, SLACK = 1e-4f;   // PARITY: steps a second; DESIGN: float rounding
	const float exact = periodS * STEPS * share;
	int steps = static_cast<int>(std::floor(exact + 0.5f));
	if (std::abs(exact + 0.5f - steps) < SLACK && steps % 2 != 0) --steps;
	const int cycle = std::max(steps, static_cast<int>(std::floor(chargeS * STEPS + SLACK)) + 1);
	return std::max(1, Frames(cycle / STEPS, fps) - Frames(chargeS, fps));
}

// The whole base that LiveReload turns into just these frames; speed is 1 or more, so there is one
inline int ReloadBase(int frames, float speed, int fps) {
	int base = frames;
	while (LiveReload(base, speed, fps) < frames) ++base;
	return base;
}

// Whether a unit's step has to look at the charges of its guns. Only an ask to shoot (BlockSalvo) sets a charge, so after a look that
// found none charged there is none until the next ask. Not saved: a new or loaded unit is looked at once.
struct ChargeWatch {
	bool open = true;
	void Asked() { open = true; }
	template<typename Shots> static bool Charged(const Shots& shots) {
		for (const ShotState& s : shots) if (s.readyAt != UNSET) return true;
		return false;
	}
	template<typename Shots> void Looked(const Shots& shots) { open = Charged(shots); }
};

// A canceled animation may never get another request to turn off its glow.
inline bool ChargeExpired(const ShotState& s, int frame) {
	constexpr float GAP_S = 0.5f;   // PARITY: aim.lua, seconds without an ask after which the charge starts again
	return s.cseen != UNSET && frame - s.cseen > Rate::Steps(GAP_S);
}

// aim.lua BlockShot: what it does before the combat script's. True: blocked, the weapon still unpacks.
// DS-000149: a ground point goes on to the combat script's gates and pays like a unit target; two ground points
// share NO_TARGET, so a charge left alone for the gap starts again there too. With keepCharge LoseTarget sees every lost target, a
// ground point too, and the glow follows the same charge, whoever the target is and however long the gun was without one
inline bool BlockAim(const ShotDef& d, ShotState& s, int target, int f) {
	if (d.aimCharge > 0) {
		const bool expired = ChargeExpired(s, f);
		if (!d.keepCharge && expired && target == NO_TARGET) s.readyAt = UNSET;
		if (s.cstart == UNSET || (!d.keepCharge && s.ctarget != target) || (expired && (!d.keepCharge || s.readyAt == UNSET))) { s.cstart = f; s.ctarget = target; }
		s.cseen = f;
	}
	return d.unpack && s.deploy < 1;
}

// port 06-001: an angle in radians brought into [-pi, pi]
inline float WrapAngle(float a) {
	constexpr float PI = 3.14159265358979f, TAU = 2 * PI;
	while (a > PI) a -= TAU;
	while (a < -PI) a += TAU;
	return a;
}

// port 06-001, 06-085: a heading arc is a centre and a half-width, radians from the hull's front. The bearing a turret takes
// for a target bearing: the target's when inside the arc, else the nearer edge; a half-width of pi or more turns all round
inline float ArcYaw(float heading, float centre, float half) {
	constexpr float PI = 3.14159265358979f;
	if (half >= PI) return WrapAngle(heading);
	const float off = std::max(-half, std::min(half, WrapAngle(heading - centre)));
	return WrapAngle(centre + off);
}

// The side a turret turns to from `now` to `goal`, both its own angles: through the middle of its arc, never through the sector it
// may not fire into. +1 or -1 where that is the long way round, 0: the short way is right.
// PARITY: faf-re ai/CAimManipulator.cpp:1345-1365: a limited arc steps by the plain difference of the two angles from its middle,
// an arc of half a turn either side (3.1405928 there) by the short way
inline int ArcWay(float now, float goal, float centre, float half) {
	constexpr float PI = 3.14159265358979f, ALL_ROUND = 3.1405928f;
	if (half >= ALL_ROUND) return 0;
	const float off = WrapAngle(goal - centre) - WrapAngle(now - centre);
	return off > PI ? 1 : (off < -PI ? -1 : 0);
}

// port 06-001: a two-joint turret (06-113) with the arc's centre on the upper joint: the upper joint's angle for a bearing
// `yaw` (already inside the whole arc); the gun's own joint takes WrapAngle(yaw - upper)
inline float UpperYaw(float yaw, float centre, float upperHalf) {
	return WrapAngle(centre + std::max(-upperHalf, std::min(upperHalf, WrapAngle(yaw - centre))));
}

// a turret on another turret: the bearing from the hull's front, as seen from the piece it stands on
inline float CarriedYaw(float heading, float carrierYaw) { return WrapAngle(heading - carrierYaw); }

// the turn left from `now` to `dest`. `way`: the side it must turn to (ArcWay), 0: the short one
inline float TurnOff(float now, float dest, int way) {
	constexpr float TAU = 2 * 3.14159265358979f, THERE = 1e-5f;
	const float off = WrapAngle(dest - now);
	if (way > 0 && off < -THERE) return off + TAU;
	if (way < 0 && off > THERE) return off - TAU;
	return off;
}

// PARITY:RE CAimManipulator::ManipulatorUpdate / Track: a turret steps toward its target first and is held against the firing
// tolerance after that, in the same tick. The aim is asked before the pieces turn here, so the test takes the angle a piece
// has at the end of the tick: `dest` once it is within one step (radians a frame), else one step nearer
inline float TurnStep(float now, float dest, float step, int way = 0) {
	const float off = TurnOff(now, dest, way);
	return std::fabs(off) <= step ? dest : now + (off > 0 ? step : -step);
}

// DESIGN: an angle carried over the +-pi seam comes back a few float steps off (about 5e-7 radians), so a tolerance of 0
// would refuse a turret that is dead on its target; 0.0006 of a degree is far below any tolerance the data states
constexpr float ANGLE_ROUNDING = 1e-5f;
inline bool WithinTolerance(float error, float tolerance) { return error <= tolerance + ANGLE_ROUNDING; }

// PARITY: YawOnlyOnTarget (XAS0306_unit.bp:243, 316; SRL0310_unit.bp:299; ai/CAimManipulator.cpp:1373-1397): only the heading decides when such a gun may fire. Its
// barrel still turns as far as its pitch arc lets it. customParams.yaw_only_on_target
inline bool PitchOnTarget(float pitchError, float tolerance, bool yawOnly) { return yawOnly || WithinTolerance(pitchError, tolerance); }

// A gun modelled raised by its rest angle turns by the aim less that angle, and so does the straight-ahead direction of its empty muzzle
// piece: the barrel itself points the rest angle higher. `dir` is that direction, of length 1 with y up; raiseCos and raiseSin are of the
// rest angle, from the caller as cosPitch below. Straight up or down there is no bearing to keep: unchanged
template<class Vec>
Vec AlongBarrel(const Vec& dir, float raiseCos, float raiseSin) {
	const float flat = std::sqrt(dir.x * dir.x + dir.z * dir.z);
	if (flat < 1e-3f) return dir;
	Vec out = dir;
	const float level = flat * raiseCos - dir.y * raiseSin;
	out.x = dir.x / flat * level;
	out.y = dir.y * raiseCos + flat * raiseSin;
	out.z = dir.z / flat * level;
	return out;
}

// The way a muzzle's flash leaves, at length 1. A model marks it with one vertex, and some store that vertex 0.01 to 0.25 elmos out: an
// effect takes its length and its speed times this vector, so such a gun's flash was up to 100 times too short. A vertex on the muzzle
// itself says nothing: unchanged. Picture only: the shot's own direction is brought to length 1 in CWeapon::UpdateWeaponVectors
template<class Vec>
Vec FlashDir(const Vec& dir) {
	const float square = dir.x * dir.x + dir.y * dir.y + dir.z * dir.z;
	if (!(square > 1e-12f) || std::fabs(square - 1.0f) < 1e-4f) return dir;   // already 1, but for rounding: the same picture as before
	const float length = std::sqrt(square);
	Vec out = dir;
	out.x = dir.x / length; out.y = dir.y / length; out.z = dir.z / length;
	return out;
}

// PARITY:RE CAimManipulator::Track (0x00630760): a gun that rests pointing straight down (the orbital laser) is tracked in
// that rest frame, so over its target it has no bearing to turn to. Here the bearing is the hull's, and it means nothing
// near the vertical: there the error is what the bearing moves the shot by, against the pitch's tolerance
constexpr float STEEP = 1.396f;   // DESIGN: 80 degrees
inline bool SteepAim(float pitch) { return std::fabs(pitch) >= STEEP; }
// cosPitch: from the caller, because synced code takes its cosine from math:: (streflop), which Core does not include
inline float BearingError(float yawError, float pitch, float cosPitch) { return SteepAim(pitch) ? yawError * std::fabs(cosPitch) : yawError; }

// PARITY: FiringTolerance of all four command units' guns and overcharge, degrees; for a weapon whose data states none
constexpr float COMMAND_TOLERANCE = 2;

// the command units' guns: the angles the two pieces have at the end of the tick (TurnStep) against the angles asked for
inline bool OnAim(float yaw, float wantedYaw, float pitch, float wantedPitch, float tolerance) {
	return WithinTolerance(std::fabs(WrapAngle(yaw - wantedYaw)), tolerance)
		&& WithinTolerance(std::fabs(WrapAngle(pitch - wantedPitch)), tolerance);
}

// The script and its flash read the same model piece before the animation
// advances. Non-cycling models use the resolved mount piece.
inline int EmissionPiece(int fallback, const std::vector<int>& pieces, int completed) {
	if (pieces.empty() || completed < 0) return fallback;
	const int piece = pieces[static_cast<std::size_t>(completed) % pieces.size()];
	return piece < 0 ? fallback : piece;
}

// pr-roster-37: the piece a weapon looks out from. A launcher in the deck has no turret, so that is the unit's base, and a ship's
// base lies on the waterline, where the engine takes a weapon for sunk and never fires it (CWeapon::CanFire): there it is the muzzle.
// A weapon that may fire under water keeps the base: the range is measured from this piece, and the original's from the unit's centre.
inline int LookoutPiece(int aimFrom, int base, int muzzle, bool afloat, bool firesSubmerged) {
	return (aimFrom == base && afloat && !firesSubmerged) ? muzzle : aimFrom;
}

// DS-000152: the muzzles of a weapon with two barrels, in the order of its barrels; empty: the one muzzle. ordered: the row
// says how its barrels fire (in turn or together), or several projectiles leave in one step.
// PARITY:units RackBones: each rack has its own barrel and its own muzzle
inline std::vector<int> DualMuzzles(bool ordered, int barrels, int muzzle, int second, int right, int left) {
	if (!ordered || barrels != 2) return {};
	if (muzzle >= 0 && second >= 0) return {muzzle, second};
	if (right >= 0 && left >= 0) return {right, left};
	return {};
}

// DS-000193: the muzzles of a mount with its own barrels (gun<n>_<k>, not a dual pair), in turn or together: muzzle, then the piece
// more(k) of barrel k from 2, up to the first the model lacks; empty: the one muzzle.
// PARITY:lua DefaultProjectileWeapon: each shot leaves from its own muzzle bone
template <typename More>
std::vector<int> MountMuzzles(bool ordered, int barrels, int muzzle, More more) {
	std::vector<int> out;
	if (!ordered || barrels < 2 || muzzle < 0) return out;
	out.push_back(muzzle);
	for (int k = 2; k <= barrels; ++k) {
		const int piece = more(k);
		if (piece < 0) break;
		out.push_back(piece);
	}
	if (out.size() < 2) out.clear();
	return out;
}

// whether a salvo leaves shot after shot. delayS: the seconds between two muzzles, as the original states them; the engine's own
// burst rate never goes below a tick, so a salvo with no delay looks spread there. One that leaves at once uses every muzzle.
// PARITY:SRL0310_unit.bp MuzzleSalvoDelay 0, MuzzleSalvoSize 4, one rack of four muzzles
inline bool SalvoInTurn(int burst, float delayS, int perShot, int fps) {
	constexpr int APART = 2;   // DESIGN: steps of 30 a second between two shots that are seen as two
	return burst > 1 && delayS * static_cast<float>(fps) >= static_cast<float>(Rate::Of30(APART, fps)) && perShot <= 1;
}

// DS-000193: the barrels of a two-sided launcher whose salvo leaves shot after shot, in firing order: one whole salvo from
// one side, over that side's barrels in turn, the next salvo from the other side. x: each barrel's place across the mount,
// in the row's order; burst: the shots of a salvo. Empty: no two sides of two or more barrels, the row's order stands.
// PARITY:lua DefaultProjectileWeapon: one firing uses one rack's muzzle bones, the next firing the next rack
inline std::vector<int> SideOrder(const std::vector<float>& x, int burst) {
	constexpr std::size_t PAIR = 2;   // DESIGN: with one barrel a side there is no side to empty
	if (burst < 2 || x.empty()) return {};
	float low = x[0], high = x[0];
	for (const float at : x) { low = std::min(low, at); high = std::max(high, at); }
	const float middle = (low + high) / 2;
	std::vector<int> sides[2];
	for (std::size_t k = 0; k < x.size(); ++k) sides[(x[k] > middle) == (x[0] > middle) ? 0 : 1].push_back(static_cast<int>(k));
	if (sides[0].size() < PAIR || sides[1].size() != sides[0].size()) return {};
	std::vector<int> out;
	for (const std::vector<int>& side : sides)
		for (int shot = 0; shot < burst; ++shot) out.push_back(side[static_cast<std::size_t>(shot) % side.size()]);
	return out;
}

// DS-000114: the slot of a cycling muzzle at frame f. In the frame a shot leaves, its flash and its projectile share the
// slot of that shot; at any other time the weapon aims with the barrel that fires next.
// PARITY:lua DefaultProjectileWeapon: one muzzle bone for a shot's flash and its projectile
// perShot: projectiles leaving in one step. Each takes the next barrel, and the next shot goes on after them.
inline int ShotSlot(const ShotState& s, int f, int perShot = 1) {
	const int each = std::max(1, perShot);
	return s.shotFrame == f && s.shots > 0 ? (s.shots - 1) * each + s.pellet : s.shots * each;
}

// DS-000071: counts a shot as it leaves. False: another projectile of a shot already counted this frame.
// PARITY:lua DefaultProjectileWeapon: the salvo loop plays the muzzle's effects and the recoil for every shot
inline bool CountShot(ShotState& s, int f) {
	if (s.shotFrame == f) {
		++s.pellet;
		return false;
	}
	++s.shots;
	s.shotFrame = f;
	s.pellet = 0;
	return true;
}

// The slot of a mount whose barrels fire together, or that names no order and fires several projectiles in one step: its projectiles take the muzzles in turn, from the first in every salvo.
// size, left: the salvo's shots and those still to come, the one leaving now already taken off; perShot: projectiles a shot.
// Between shots the weapon aims with the muzzle that fires next, between salvos with the first.
// PARITY:lua DefaultProjectileWeapon: RackFireTogether fires every rack from its own muzzle bone, from the first rack on
inline int SalvoSlot(const ShotState& s, int f, int size, int left, int perShot) {
	const int gone = std::max(0, size - left), each = std::max(1, perShot);
	if (s.shotFrame == f) return std::max(0, gone - 1) * each + s.pellet;
	return left > 0 ? gone * each : 0;
}

// whether the projectile leaving now has a flash: a shot's first one, and with a list of muzzles one at each of them
inline bool Flashes(std::size_t muzzles, const ShotState& s) {
	return s.pellet == 0 || static_cast<std::size_t>(s.pellet) < muzzles;
}

// the barrels a shot kicks (aim.lua FireWeapon), from 0; shots: counted with this one; perShot: projectiles leaving in one
// step, each from its own barrel
enum class BarrelOrder : uint8_t { Single, Together, Alternate };
inline void Kicked(BarrelOrder order, int barrels, int shots, std::vector<int>& out, int perShot = 1) {
	out.clear();
	const int each = std::max(1, std::min(perShot, barrels));   // no barrel twice in one shot
	if (order == BarrelOrder::Together) { for (int k = 0; k < barrels; ++k) out.push_back(k); }
	else if (order == BarrelOrder::Alternate) { for (int k = 0; k < each; ++k) out.push_back(((shots - 1) * std::max(1, perShot) + k) % barrels); }
	else { for (int k = 0; k < each; ++k) out.push_back(k); }
}

// the tick length in ms for a unit count (pm_tick.lua)
inline int TickMs(int units, int fullUnits, int maxMs) {
	constexpr int TICK = 100;   // DESIGN: the 100 ms tick
	return units <= fullUnits ? TICK : std::min(maxMs, TICK * units / fullUnits);
}

// the base framework's Sleep: whole frames, at least one
inline int SleepFrames(float ms, int fps) {
	constexpr int MS = 1000;   // DESIGN: milliseconds per second
	return std::max(1, static_cast<int>(std::floor(ms / float(MS / fps))));
}

} // namespace KT1::Core::UnitScript

#endif
