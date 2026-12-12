/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: attacking aircraft (mov_gunship_circle.lua, mov_air_pass.lua): what the rule keeps, and its geometry. No engine include.

#ifndef KT1_CORE_AIRATTACK_STATE_H
#define KT1_CORE_AIRATTACK_STATE_H

#include <cstdint>
#include <map>

namespace KT1::Core::AirAttack {

constexpr uint32_t SAVE_VERSION = 3;   // DESIGN: the save's format (3: MOV-016 v10 build and repair circles)
constexpr int32_t NONE = -1;           // DESIGN: no unit, no frame

struct CircleDef {                     // a gunship or builder def, elmos; below 0: none
	float range = 0, height = NONE;    // range: its weapons' reach; height: its attack height (none: its cruise height)
	int32_t every = 1;                 // MOV-PAR M-7: steps between re-rolls, at least (at most twice this)
	int32_t reacquire = 0;             // steps; 0: none
	float startTurn = 0;               // MOV-016 v10: the radius base while building or repairing
	bool dirChange = true;             // MOV-016 v10: a re-roll may flip the direction
	template<class A> void Walk(A& a) { a(range, height, every, reacquire, startTurn, dirChange); }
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
	float lead = 0, near = 0, minExtra = 0;                   // lead: radians; near: of the radius, the smallest circle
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
};

// +1 or -1: the way the unit already moves round the target; +1 when it is still
float Side(float tx, float tz, float ux, float uz, float vx, float vz);
// the radius the goal sits on before the lead angle's share: it shrinks as the unit drifts out and grows as it cuts in
float GoalRadius(float radius, float distance, float near);
// MOV-PAR M-7: the circle radius for a draw in [0, 1): the range times a share in the band (x airShare against an aircraft)
float CircleRadius(float range, float draw, bool air, const Values& v);
// MOV-PAR M-7: the circle height for a draw in [0, 1): the base height, up to heightShare of it either way
float CircleHeight(float base, float draw, const Values& v);
// MOV-016 v10: the direction after a re-roll: a coin draw under 0.52 flips it, a def that keeps its direction does not
float NextDir(float dir, float draw, bool change);
// MOV-016 v10: what the unit circles: a build or repair focus wins over an attack target; hover-over-attack units never circle
enum class CircleMode { None, Attack, Work };
CircleMode CircleModeOf(bool hoverOverAttack, bool hasAttack, bool hasFocus);
bool Passed(float minD, float d, float trigger);   // the distance rises again after its lowest point within the trigger
float Draw(float random, float mult);              // R4: the break-off distance as a multiple, 1 to mult
// MOV-016 v10: a fighter-bomber lining up a bomb pass on a ground or naval (non-air) target, not under a move order
bool BomberOn(bool fighterBomber, bool hasTarget, bool airTarget, bool moveOrder);
// MOV-016 v10: base times mult while on, base itself while off (the bomb pass: speed share under 1, break-off lengths over 1)
float BomberScale(float base, float mult, bool on);
// a drop of the attack order is given back for this unit still
bool GivesBack(const Pass& p, int32_t f, int32_t window);

} // namespace KT1::Core::AirAttack

#endif
