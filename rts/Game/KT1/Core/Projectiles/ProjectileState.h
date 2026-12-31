/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core (LUA-FREE S22): the flights, the pass corridors and the per-step guidance of cmb_projectiles.lua, in
// its order (positions, random draws and writes included). No engine include: the adapter implements World.

#ifndef KT1_CORE_PROJECTILES_PROJECTILESTATE_H
#define KT1_CORE_PROJECTILES_PROJECTILESTATE_H

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Projectiles/MeanMove.h"
#include "Game/KT1/Core/Projectiles/ProjectileMath.h"
#include "Game/KT1/Core/Projectiles/ScriptClimb.h"

namespace KT1::Core::Projectiles {

constexpr int32_t NONE = -1;

// GroundPoint takes a box by its bottom; the engine keeps its centre
constexpr float BoxBottom(float centre, float height) { return centre - 0.5f * height; }

// per weapon def (the Lua's WD, LOW, STRAIGHT and DIRECT)
// PARITY: a few missiles' own scripts change top speed, acceleration and turn rate a while after launch. -1: unchanged.
struct Stage {
	int32_t at = 0;                     // steps after creation
	float top = -1, accel = -1, turn = -1;   // elmos a step; elmos a step squared; radians a step
};

struct Spec {
	std::array<Stage, 3> stages{};     // in time order
	int32_t stageCount = 0;
	float stageAccelRandom = 0;    // the acceleration a stage sets differs by up to this for each shot, drawn once as the stage starts (elmos a step squared)
	bool stagedAccel = false;      // AtAge: a stage has set the acceleration
	bool flight = false;           // WD: steered or high arc
	bool steer = false, high = false, under = false, lead = false;
	bool guidedLead = true;        // DS-000165: a steered shot leads its target (the original projectile's own LeadTarget; `lead` is the weapon's)
	bool water = false;            // steers from its water entry
	bool loft = false;             // port 07-014, 07-017: climbs to a height set by the distance, then dives
	float loftRandom = 0;          // each lofted shot's height differs by up to this share
	Climb climb;                   // the original's flight script, in place of loft's arc
	bool keepLaunch = false;       // a launcher that stands at one pitch: the lofted shot leaves as launched, only its turn is the loft one
	bool ground = false;           // aims at one ground point
	bool burst = false;            // port 07-032: bursts at the height above the surface it was aimed at
	bool low = false, straight = false, direct = false;
	bool push = false;             // unsteered, but speeds up along its flight (accel, top)
	bool collideSurface = true;    // the surface gates (07-042): terrain and water, entities, water alone
	bool collideEntity = true;
	bool destroyOnWater = true;
	bool waterFace = false;        // it ends at the water: a ground point over water is on the water's face, not on the bed
	float zig = 0;                 // elmos
	int32_t zigEvery = 1;          // steps
	float termMult = 0.27f;        // a flight script's last part: its weave times this (TerminalZigZagMultiplier)
	float turn = 0;                // radians a step
	float randomness = 0;          // firing_randomness, degrees: the spread of a high shell's launch angles (DS-000166)
	float fixedSpread = 0;         // fixed_spread_radius, elmos: a high shell's launch angles spread by the distance instead (FixedSpreadDegrees)
	float speed = 0;               // elmos a step
	float speedRandom = 0;         // the standard deviation of a shell's launch speed (elmos a step); CCannon draws a low shell's
	float reduceDist = 0;          // a high shell: closer than this (elmos) its speed falls (ShortShotSpeed); a low one leaves CCannon slowed
	float groundSpread = NONE, groundMargin = NONE;   // < 0: the values'
	float gravity = 0;             // the weapon def's own (elmos a step squared)
	float vary = 0;                // each shot's speed and heading differ by up to this share
	float turnRandom = 0, accelRandom = 0;   // each shot's turn rate and acceleration differ by up to this, evenly drawn (radians a step; elmos a step squared)
	float top = 0, accel = 0;      // a shot that starts at `speed` and speeds up to `top` (elmos a step, a step squared)
	float range = 0;               // DS-000039: the weapon's range (elmos), for a speeding-up shot's lifetime
	int32_t lostLife = 0;          // steps a steered shot lives on once its target is gone and it has no new one; 0: it flies out its own life
	// a shot that slows once its target is gone (lostStop > 0): held to lostTop, then losing lostAccel a step, still after lostStop steps
	float lostTop = 0, lostAccel = 0;   // elmos a step; elmos a step squared, above 0 slows
	int32_t lostStop = 0;          // steps
	int32_t selfDestruct = 0;      // steps after its creation it explodes where it is; 0: never
	bool lostInWater = false;      // it splits in the water: until then it only falls, and its target's death changes nothing
};

// The spec a steered shot flies by `age` steps after its creation: every stage reached, applied in order.
inline Spec AtAge(const Spec& w, int32_t age) {
	Spec s = w;
	for (int32_t i = 0; i < w.stageCount && age >= w.stages[i].at; ++i) {
		const Stage& g = w.stages[i];
		if (g.top >= 0) s.top = g.top;
		if (g.accel >= 0) { s.accel = g.accel; s.stagedAccel = true; }
		if (g.turn >= 0) s.turn = g.turn;
	}
	return s;
}

// The `stages` weapon param: "seconds:speed:accel:turn;..." in map units a second (and a second squared) and degrees a
// second, "-" for unchanged. A turn of 0 is no turn at all (a Spec's plain 0 would mean the values' default turn).
inline void ParseStages(const char* text, float elmosPerMu, int32_t stepsPerSecond, Spec& s) {
	const float rate = static_cast<float>(stepsPerSecond);
	s.stageCount = 0;
	while (text != nullptr && *text != 0 && s.stageCount < static_cast<int32_t>(s.stages.size())) {
		float v[4] = {-1, -1, -1, -1};
		for (int i = 0; i < 4; ++i) {
			char* end = nullptr;
			const float x = std::strtof(text, &end);
			if (end != text) { v[i] = x; text = end; } else if (*text == '-') ++text;
			if (*text == ':') ++text;
		}
		Stage& g = s.stages[s.stageCount++];
		g.at = static_cast<int32_t>(v[0] * rate + 0.5f);
		g.top = v[1] < 0 ? -1 : v[1] * elmosPerMu / rate;
		g.accel = v[2] < 0 ? -1 : v[2] * elmosPerMu / (rate * rate);
		g.turn = v[3] < 0 ? -1 : std::max(v[3] * 3.14159265f / 180.0f / rate, 1e-6f);
		if (*text != ';') break;
		++text;
	}
}

// DS-000039: steps a shot needs to cover `dist` starting at `v0` and gaining `a` a step up to `top` (elmos, a step).
// FAF gives a launched shot its weapon's ProjectileLifetime, not a top-speed time, so a shot that starts slow still
// reaches its full range; the stock LaserCannon TTL (range / top speed) runs out short of it.
inline int32_t AccelSteps(float dist, float v0, float a, float top) {
	if (dist <= 0) return 0;
	if (v0 <= 0 && a <= 0) return 0;
	float covered = 0, v = v0;
	int32_t n = 0;
	while (covered < dist && n < 100000) {
		const float was = v;
		v = a > 0 ? std::min(top > 0 ? top : v + a, v + a) : v;
		covered += (was + v) / 2;   // MeanMove.h
		++n;
	}
	return n;
}
// The lifetime a launched shot keeps: never shorter than the stock one, long enough to cross the weapon's range.
inline int32_t SpedUpTtl(int32_t stockTtl, const Spec& w) {
	if (w.accel <= 0 || w.range <= 0) return stockTtl;
	return std::max(stockTtl, AccelSteps(w.range, w.speed, w.accel, w.top) + 1);
}

struct Values {
	float elmosPerMu = 1;
	int32_t stepsPerSecond = 1;
	int32_t stepsPerTick = 1;      // the Lua's 3 frames in a reference tick
	int32_t sweepSteps = 1;        // H.Every(1)
	float waterLevel = 0;          // elmos: minus the water clearance
	float groundClearance = 0;     // elmos; how far above the surface the weave's offset leaves the steer point
	float groundPointMargin = 0, groundPointSpreadUnit = 0, groundPointSpreadGround = 0;
	float zeroTurn = 0;            // radians a step
	float shellGravity = 0;        // elmos a step squared
	bool hasTorpDrop = false;
	float entryStopTicks = 0, sinkDepth = 0, runDepth = 0;   // ticks; map units
	std::vector<std::pair<float, float>> ramp;       // ticks, map units a second
};

struct Flight {
	// Keep "lost unit" distinct from a ground reference (NONE) in the
	// existing signed save field, without retaining a recyclable unit ID.
	static constexpr int32_t DETACHED = -2;
	int32_t def = NONE;
	int32_t created = 0;
	int32_t unit = NONE;
	std::optional<V3> aim;         // gx, gy, gz (elmos)
	std::optional<V3> point;       // the ground point (elmos; the tests read it)
	float y0 = 0;
	float extraG = 0;
	std::optional<float> burstAt;  // elmos above the surface
	std::optional<V3> apex;        // a lofted shot still climbing: the top of its arc
	bool wet = false;
	int32_t wetFrame = 0;
	float airSpeed = 0;
	bool lost = false;
	std::optional<V3> dir;
	bool dirOwn = false;
	V3 off;                        // ox, oy, oz
	std::optional<int32_t> nextZig;
	std::optional<float> zig;      // a split torpedo's own weave
	std::optional<int32_t> zigEvery;
	std::optional<float> turn;     // set by another rule (a lure, a redirect): radians a step, in place of the def's
	std::optional<float> accel;    // its own acceleration (accelRandom), in place of the def's
	float launchDist = 0;          // not used any more; it keeps its place in the save
	bool terminal = false;         // 07-018: latched terminal shrink (once on, stays on)
	// the tests read these
	std::optional<float> peak, minClear, maxDepth;
	std::optional<int32_t> backFrame;
	float bx = 0, bz = 0;
	std::optional<V3> lastAim;     // map units
	V3 lastOff;
	int32_t offsets = 0;
	// a shot whose target is gone asks its weapon once, a tick later; with no new target it explodes where it is at `endAt`
	static constexpr int32_t ASKED = -2;
	int32_t askAt = NONE;          // step; NONE: has its target; ASKED: done
	int32_t endAt = NONE;          // step; NONE: no such end
	int32_t lostAt = NONE;         // step a shot that slows lost its target; NONE: it has one
	// a flight script's place (Climb): the leg, how many parts of it are done, the step it ends on, the glide's turn (radians a step) and steps left
	Leg leg = Leg::None;
	int32_t legPart = 0, legEnd = NONE;
	float glideTurn = 0, glideLeft = 0;
	std::optional<float> top;      // its own top speed (elmos a step) once its script has set one, in place of the def's
};

struct Pass {
	std::vector<int32_t> list;     // the passed units, in the cylinder query's order
	int32_t target = NONE;
};

struct ShotTarget {
	int32_t unit = NONE;
	std::optional<V3> ground;
};

// Explicit script changes replace the whole reference. Never expose a previous
// ground snapshot or its cached script fields alongside the new reference.
inline void ReplaceTarget(Flight& f, const ShotTarget& target) {
	f.unit = target.unit;
	f.aim = target.unit == NONE ? target.ground : std::nullopt;
	if (target.unit != Flight::DETACHED) f.point.reset();   // a lofted shot flies on to where the lost unit last was
	f.lastAim.reset();
	f.lastOff = {};
	f.lost = f.unit < 0 && !f.aim;
	if (target.unit != Flight::DETACHED) f.leg = Leg::None;   // PARITY:faf defaultantiprojectile.lua:73-78, 239-243: a flare or a redirector ends its script
	if (target.unit != Flight::DETACHED) f.askAt = f.endAt = f.lostAt = NONE;   // a new aim; a lost unit leaving the game changes nothing
}

class World {
public:
	virtual ~World() = default;
	virtual bool ShotPosition(int32_t pro, V3& p) = 0;        // false: gone
	virtual bool ShotVelocity(int32_t pro, V3& v) = 0;
	virtual void SetShotVelocity(int32_t pro, const V3& v) = 0;   // a velocity it is given: a launch, a stop
	virtual void StepShotVelocity(int32_t pro, const V3& v, float ceiling = NO_CEILING) = 0;   // a change in flight, once a step at most a cause (MeanMove.h)
	virtual void SetShotGravity(int32_t pro, float g) = 0;
	virtual bool ShotSpent(int32_t) { return false; }        // it has hit and is only fading
	virtual int32_t ShotTtl(int32_t) { return -1; }          // DS-000039; < 0: unknown
	virtual void SetShotTtl(int32_t, int32_t) {}
	virtual ShotTarget TargetOf(int32_t pro) = 0;
	virtual bool UnitValid(int32_t unit) = 0;
	virtual bool UnitDead(int32_t unit) = 0;
	virtual bool UnitPosition(int32_t unit, V3& p) = 0;
	virtual bool UnitMid(int32_t unit, V3& p) = 0;
	virtual bool UnitVelocity(int32_t unit, V3& v) = 0;
	virtual int32_t AllyTeam(int32_t unit) = 0;
	virtual float Radius(int32_t unit) = 0;
	virtual float Heading(int32_t unit) = 0;
	virtual void UnitBox(int32_t unit, float& sx, float& sy, float& sz, float& cy, float& cz) = 0;   // full scales; the bottom (Y) and centre (Z) from pos
	virtual bool Passable(int32_t unit) = 0;                  // mobile and not a wall
	virtual void UnitsInCylinder(float x, float z, float r, std::vector<int32_t>& out) = 0;
	virtual bool Collides(int32_t unit) = 0;                  // the projectile bit of its collidable state
	virtual void SetCollides(int32_t unit, bool on) = 0;
	virtual float Ground(float x, float z) = 0;
	virtual float Random() = 0;                               // the synced math.random()
	virtual int32_t Retarget(int32_t pro) { return NONE; }    // what the firing weapon aims at now; NONE: nothing
	virtual bool LauncherGone(int32_t pro) { return false; }  // the unit that fired it has left the game
	virtual void Detonate(int32_t pro) {}                     // it explodes where it is
};

// a high-arc shell's record (GG.CmbProjectiles.log); elmos and steps
struct ShellLog {
	bool made = false;
	float v = 0, R = 0;
	V3 from;
	float aimX = 0, aimZ = 0;
};

class ProjectileState {
public:
	std::vector<Spec> specs;       // by weapon def id
	Values values;
	Trig trig;
	std::map<int32_t, Flight> flights;       // by projectile id
	std::map<int32_t, Pass> passList;        // by projectile id
	std::map<int32_t, int32_t> passes, pins; // by unit: shots passing it, shots aimed at it (absent: none)
	std::map<int32_t, bool> origCollide;     // by unit: its own flag while shots pass it

	ShellLog Created(int32_t pro, int32_t owner, int32_t weapon, int32_t step, World& world);
	void Destroyed(int32_t pro, World& world);
	void UnitGone(int32_t unit);
	// every unit a flight takes as its target goes through here, or UnitGone will not find the flight
	void Follow(int32_t pro, Flight& f, int32_t unit) {
		ReplaceTarget(f, {unit, {}});
		Followed(pro, unit);
	}
	void FollowedAll();   // after a load, once passList stands
	void GameFrame(int32_t step, World& world);
	bool Slowing(int32_t pro) const {   // it lost its target and slows down: nothing may speed it up
		const auto it = flights.find(pro);
		return it != flights.end() && it->second.lostAt >= 0;
	}
	bool Steers(int32_t pro) const {   // Steer sets its speed too
		const auto it = flights.find(pro);
		return it != flights.end() && specs[it->second.def].steer;
	}

private:
	void Followed(int32_t pro, int32_t unit);
	// by unit: the flights that took it as their target, ended ones and ones that turned elsewhere among them, so a unit's
	// end need not walk every flight. Looked up only, never walked; not saved
	std::unordered_map<int32_t, std::vector<int32_t>> followers;
	// the same for the passes a unit has a part in, as their target or in their list; kept where kt1ruledirect has 4
	std::unordered_map<int32_t, std::vector<int32_t>> passers;
	void Passes(int32_t pro, int32_t unit);
	void Refresh(int32_t unit, World& world);
	void EndPass(int32_t pro, World& world);
	std::optional<V3> GroundPoint(const Spec& w, const Flight& f, World& world);
	std::optional<V3> TargetPos(const Flight& f, const V3* from, World& world);
	void LeadLow(int32_t pro, const Spec& w, World& world);
	float GainingLaunch(int32_t pro, const Spec& w, World& world);
	void LeadStraight(int32_t pro, const Spec& w, World& world);
	void Vary(int32_t pro, float share, World& world);
	void Loft(int32_t pro, Flight& f, const V3& p, World& world);
	void NextLeg(int32_t pro, Flight& f, const Spec& w, int32_t step, World& world);
	ShellLog HighShell(int32_t pro, Flight& f, const Spec& w, const V3& p, World& world);
	void HighStep(int32_t pro, Flight& f, int32_t step, World& world);
	void Steer(int32_t pro, Flight& f, const Spec& w, int32_t step, World& world);
	void LostTarget(int32_t pro, Flight& f, const Spec& w, int32_t step, World& world);
	V3 AimDirection(Flight& f, const Spec& w, const V3& at, V3 dir, V3 aim, float speed, bool torp, int32_t step, World& world);
};

} // namespace KT1::Core::Projectiles

#endif
