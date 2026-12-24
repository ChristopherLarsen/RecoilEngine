/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: attacking aircraft (mov_gunship_circle.lua, mov_air_pass.lua): what the rule keeps, and its geometry. No engine include.

#ifndef KT1_CORE_AIRATTACK_STATE_H
#define KT1_CORE_AIRATTACK_STATE_H

#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

namespace KT1::Core::AirAttack {

// DESIGN: the save's format (2: MOV-PAR M-7 circles re-roll; 3: MOV-016 v10 build and repair circles; 4: RECHECK 03-005
// orbit bands). Loads of 2 and 3 still read (LoadV2 / LoadV3 below)
constexpr uint32_t SAVE_VERSION = 5;   // 5: a def's own share band (LoadV4)
constexpr int32_t NONE = -1;           // DESIGN: no unit, no frame
constexpr int32_t GROUND = -3;         // DESIGN: the target of a gunship's circle round a point on the ground (DS-000125)
// what an attack order's parameters name: one a unit, three or more a point
enum class AttackCentre { None, Unit, Ground };
constexpr AttackCentre AttackCentreOf(bool attackOrder, int params) {
	if (!attackOrder) return AttackCentre::None;
	return params == 1 ? AttackCentre::Unit : params >= 3 ? AttackCentre::Ground : AttackCentre::None;   // DESIGN: x, y, z
}
// only a real unit can die and leave its attacker to pick the next target
constexpr bool DiedInCircle(int32_t target, bool attackMode, bool living) { return attackMode && target >= 0 && !living; }
// an attack order at the queue's head that no longer has a target; a ground attack always has one
constexpr bool AttackGone(AttackCentre c, bool unitExists) { return c == AttackCentre::None || (c == AttackCentre::Unit && !unitExists); }
// DS-000175: what a gunship does about its next target once the last one died, by the order at the head of its queue.
// Stop: the player's own orders go first; Hold: its idle AI already took the gun's pick, which only gets the re-acquire delay;
// Pick: it takes the gun's pick itself
enum class Reacquire { Stop, Hold, Pick };
constexpr Reacquire ReacquireOf(size_t queued, bool attackOrder, bool internalOrder, bool targetGone) {
	if (queued == 0) return Reacquire::Pick;
	if (queued != 1 || !attackOrder) return Reacquire::Stop;
	return targetGone ? Reacquire::Pick : internalOrder ? Reacquire::Hold : Reacquire::Stop;
}
// a gun of the gunship and the target its normal choice holds (below 0: none)
struct GunPick {
	bool autoInitiate = false;
	int32_t target = NONE;
};
// DS-000175 (PARITY:faf-re CAiAttackerImpl::FindBestEnemy): the next target is the normal pick of a gun that starts attacks
// (AutoInitiateAttackCommand), aircraft included, with no sight radius of its own; with no such gun, the first gun's.
// onlyStarters: a transport takes no next target without such a gun (PARITY:faf-re ai/CAcquireTargetTask.cpp:374-620)
inline int32_t NextTarget(const std::vector<GunPick>& guns, bool onlyStarters = false) {
	bool flagged = false;
	for (const GunPick& g : guns) {
		if (!g.autoInitiate) continue;
		flagged = true;
		if (g.target >= 0) return g.target;
	}
	return flagged || onlyStarters || guns.empty() || guns[0].target < 0 ? NONE : guns[0].target;
}
constexpr int32_t FOCUS = -2;          // DESIGN: the target of a builder's circle round a work that is not a unit (a reclaim of a feature)

struct CircleDef {                     // a gunship or builder def, elmos; below 0: none
	float range = 0, height = NONE;    // range: its weapons' reach; height: its attack height (none: its cruise height)
	int32_t every = 1;                 // MOV-PAR M-7: steps between re-rolls, at least (at most twice this)
	int32_t reacquire = 0;             // steps; 0: none
	float startTurn = 0;               // MOV-016 v10: the radius base while building or repairing
	bool dirChange = true;             // MOV-016 v10: a re-roll may flip the direction
	float orbitLo = 0, orbitHi = 0;    // RECHECK 03-005: a fixed radius band (elmos) in place of the drawn radius; 0: none
	float minShare = 0, maxShare = 0;  // N38: its own band of the base (CirclingRadiusChangeMinRatio, MaxRatio); 0: the common one in Values
	template<class A> void Walk(A& a) { a(range, height, every, reacquire, startTurn, dirChange, orbitLo, orbitHi, minShare, maxShare); }
};
struct Circle {                        // a gunship or builder
	int32_t target = NONE, since = 0, nextAfter = NONE, diedAt = NONE, holdTarget = NONE, holdUntil = NONE;
	float dir = 1, gx = 0, gz = 0;
	bool ownGoal = false;              // its move type keeps our goal while it attacks
	float radius = 0, height = NONE;   // MOV-PAR M-7: the drawn circle radius and height (elmos)
	int32_t rollAt = NONE;             // MOV-PAR M-7: the step of the next re-roll
	int32_t mode = 0;                  // MOV-016 v10: its CircleMode (attack target or build/repair focus)
	template<class A> void Walk(A& a) { a(target, since, nextAfter, diedAt, holdTarget, holdUntil, dir, gx, gz, ownGoal, radius, height, rollAt, mode); }
};
struct PassDef {                       // a winged attacker's def, elmos
	float swing = 0, mult = 1, trigger = 0;
	bool hold = false;                 // it holds its heading to the break-off point on every pass
	template<class A> void Walk(A& a) { a(swing, mult, trigger, hold); }
};
struct Pass {                          // a winged attacker
	bool hasMin = false, out = false, hasTag = false;
	bool attacked = false;             // lastAtk
	float minD = 0;
	int32_t tag = 0, passes = 0, wides = 0, resumed = 0;
	int32_t resume = NONE, resumeUntil = NONE, lastAt = 0, lastTarget = NONE;
	template<class A> void Walk(A& a) {
		a(hasMin, out, hasTag, attacked, minD, tag, passes, wides);
		a(resumed, resume, resumeUntil, lastAt, lastTarget);
	}
};
struct Values {
	float lead = 0, near = 0, minExtra = 0;                   // lead, near: no longer used, kept for the save format
	float minShare = 0, maxShare = 0, airShare = 1, heightShare = 0;   // MOV-PAR M-7: radius band of the range, x against aircraft; height +/-
	int32_t period = 1, window = 0, idleEvery = 1;            // steps
	template<class A> void Walk(A& a) { a(lead, near, minExtra, minShare, maxShare, airShare, heightShare, period, window, idleEvery); }
};
struct State {
	Values values;
	std::map<int32_t, CircleDef> circleDefs;
	std::map<int32_t, PassDef> passDefs;
	std::map<int32_t, Circle> circles;
	std::map<int32_t, Pass> passes;
	template<class A> void Walk(A& a) { a(values, circleDefs, passDefs, circles, passes); }

	// older saves: their defs lack the later fields, which keep their defaults
	struct CircleDefV4 {               // save 4: no share band of its own
		CircleDef d;
		template<class A> void Walk(A& a) { a(d.range, d.height, d.every, d.reacquire, d.startTurn, d.dirChange, d.orbitLo, d.orbitHi); }
	};
	struct CircleDefV3 {               // save 3: no orbit band
		CircleDef d;
		template<class A> void Walk(A& a) { a(d.range, d.height, d.every, d.reacquire, d.startTurn, d.dirChange); }
	};
	struct CircleDefV2 {               // save 2: gunships only, no build circle fields
		CircleDef d;
		template<class A> void Walk(A& a) { a(d.range, d.height, d.every, d.reacquire); d.startTurn = 41.0f; }   // the defs' start-turn default
	};
	struct CircleV2 {                  // save 2: no mode; every circle was round an attack target
		Circle c;
		template<class A> void Walk(A& a) {
			a(c.target, c.since, c.nextAfter, c.diedAt, c.holdTarget, c.holdUntil, c.dir, c.gx, c.gz, c.ownGoal, c.radius, c.height, c.rollAt);
			c.mode = 1;                // CircleMode::Attack
		}
	};
	template<class A> void LoadV4(A& a) { LoadDefs<CircleDefV4>(a); }
	template<class A> void LoadV3(A& a) { LoadDefs<CircleDefV3>(a); }
	template<class D, class A> void LoadDefs(A& a) {
		std::map<int32_t, D> defs;
		a(values, defs, passDefs, circles, passes);
		circleDefs.clear();
		for (const auto& [id, x] : defs) circleDefs[id] = x.d;
	}
	template<class A> void LoadV2(A& a) {
		std::map<int32_t, CircleDefV2> defs;
		std::map<int32_t, CircleV2> old;
		a(values, defs, passDefs, old, passes);
		circleDefs.clear();
		circles.clear();
		for (const auto& [id, x] : defs) circleDefs[id] = x.d;
		for (const auto& [id, x] : old) circles[id] = x.c;
	}
};

// +1 or -1: the way the unit already moves round the target; +1 when it is still
float Side(float tx, float tz, float ux, float uz, float vx, float vz);
// where a circling unit makes for, from the target: its own place (dx, dz) moved `ahead` along the tangent (dir: +1 or -1), set
// back on the ring. PARITY: faf-re CUnitMotion.cpp:3339-3356
struct Offset { float x = 0, z = 0; };
Offset RingPoint(float dx, float dz, float radius, float dir, float ahead);
// MOV-PAR M-7: the circle radius for a draw in [0, 1): the range times a share in the band (x airShare against an aircraft)
float CircleRadius(float range, float draw, bool air, const Values& v);
// the band this def draws in: its own where it has one, else the common one
Values BandOf(const CircleDef& d, Values v);
// MOV-PAR M-7: the circle height for a draw in [0, 1): the base height, up to heightShare of it either way
float CircleHeight(float base, float draw, const Values& v);
// MOV-016 v10: the direction after a re-roll: a coin draw under 0.52 flips it, a def that keeps its direction does not
float NextDir(float dir, float draw, bool change);
// MOV-016 v10: what the unit circles: a build or repair focus wins over an attack target; hover-over-attack units never circle
// Approach: it has the attack order, but the target is not handed over yet: it flies straight at it
enum class CircleMode { None, Attack, Work, Approach };
static_assert(static_cast<int32_t>(CircleMode::Attack) == 1, "State::CircleV2 loads old circles as mode 1");
CircleMode CircleModeOf(bool hoverOverAttack, bool hasAttack, bool hasFocus);
constexpr bool Attacking(int32_t mode) { return mode == static_cast<int32_t>(CircleMode::Attack) || mode == static_cast<int32_t>(CircleMode::Approach); }
// RECHECK 03-005: a radius drawn in a fixed band [lo, hi] for a draw in [0, 1)
float BandRadius(float lo, float hi, float draw);
bool Passed(float minD, float d, float trigger);   // the distance rises again after its lowest point within the trigger
float Draw(float random, float mult);              // R4: the break-off distance as a multiple, 1 to mult
// MOV-016 v10: a fighter-bomber lining up a bomb pass on a ground or naval (non-air) target, not under a move order
bool BomberOn(bool fighterBomber, bool hasTarget, bool airTarget, bool moveOrder);
// MOV-016 v10: base times mult while on, base itself while off (the bomb pass: speed share under 1, break-off lengths over 1)
float BomberScale(float base, float mult, bool on);
// PARITY: faf-re CUnitAttackTargetTask.cpp:1263-1267. An attack run starts where the target comes within the range of the first
// weapon that can hit it, or within the engage distance, whichever is met first. weaponRange 0: not given
constexpr float RunStart(float engageDistance, float weaponRange) { return weaponRange > engageDistance ? weaponRange : engageDistance; }
// Air.EngageDistance, map units. PARITY: faf-re resource/blueprints/RUnitBlueprint.cpp:308: 0 where the blueprint sets none, as no gunship's does
constexpr float ENGAGE_DISTANCE = 0.0f;
// The original's winged aircraft write theirs: 50 (UEA0103_unit.bp) or 75; only DAA0206 has none. Our defs name only what differs from 50
constexpr float WINGED_ENGAGE_DISTANCE = 50.0f;
// N47: whether a hovering attacker circles its target yet. Until the attack task hands the target over, at RunStart, it flies straight at it.
// PARITY: faf-re CUnitAttackTargetTask.cpp:1263-1267, :1320, CUnitMotion.cpp:3450-3457, :4119-4123. A unit once handed over stays
// so while it is the target; a point on the ground cannot move away, so one out of reach is a new order
constexpr bool HandedOver(float distance, float runStart, bool circling, bool ground) { return distance <= runStart || (circling && !ground); }
constexpr float RESUME_WINDOW_S = 1.0f;   // DESIGN (mov_air_pass RESUME_WINDOW): seconds
// a drop of the attack order is given back for this unit still
bool GivesBack(const Pass& p, int32_t f, int32_t window);

} // namespace KT1::Core::AirAttack

#endif
