/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: command units (unit_cmd_core, unit_cmd_shot, unit_cmd_move, unit_cmd_death): what the rule keeps, and its arithmetic. No engine include.

#ifndef KT1_CORE_COMMANDER_STATE_H
#define KT1_CORE_COMMANDER_STATE_H

#include <cstdint>
#include <map>
#include <vector>

namespace KT1::Core::Commander {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: the save's format
constexpr int32_t NONE = -1;           // DESIGN: no unit, no frame, not seen yet

struct Def {                           // a unit def
	bool command = false, mobile = false, structure = false;
	float deathScale = 1, regen = 0;
	template<class A> void Walk(A& a) { a(command, mobile, structure, deathScale, regen); }
};
struct Arrival {                       // CMD-001, CMD-003, CMD-009, CMD-010, CMD-011; elmos, steps
	float hidden = 0, arrival = 0, storesDelay = 0, podDrop = 0, podDef = NONE, boxX = 0, boxY = 0, boxZ = 0;
	float massStore = 0, energyStore = 0, baseMass = 0, baseEnergy = 0, vision = 0, waterVision = 0, tick = 1, refTick = 0;
	template<class A> void Walk(A& a) {
		a(hidden, arrival, storesDelay, podDrop, podDef, boxX, boxY, boxZ);
		a(massStore, energyStore, baseMass, baseEnergy, vision, waterVision, tick, refTick);
	}
};
struct Shot {                          // CMD-005
	float weapon = NONE, period = 0, radius = 0, detect = 0, range = 0, minStored = 0, dmgMin = 0, dmgMax = 0;
	float fraction = 0, perDamage = 1, vsStructure = 0, vsCommand = 0, slack = 0;   // slack: elmos the search reaches further
	template<class A> void Walk(A& a) {
		a(weapon, period, radius, detect, range, minStored, dmgMin, dmgMax);
		a(fraction, perDamage, vsStructure, vsCommand, slack);
	}
};
struct Move {                          // T51
	float direct = 0, radius = 0, arrival = 0, behind = 0, giveUp = 0;
	template<class A> void Walk(A& a) { a(direct, radius, arrival, behind, giveUp); }
};
struct Death {                         // CMD-012
	float rIn = 0, rOut = 0, dIn = 0, dOut = 0, weapon = NONE, elmosPerMu = 1;
	template<class A> void Walk(A& a) { a(rIn, rOut, dIn, dOut, weapon, elmosPerMu); }
};
struct Values {
	Arrival arrival;
	Shot shot;
	Move move;
	Death death;
	template<class A> void Walk(A& a) { a(arrival, shot, move, death); }
};
// The hidden-selection bridge forwards a player's click as a script
// command. Ordinary scenario orders (player -1) bypass the input lock.
inline bool PlayerOrder(bool bridge, int32_t player, bool fromLua) {
	return bridge || (player >= 0 && !fromLua);
}

struct Unit {
	int32_t born = 0, team = 0, pod = NONE, under = NONE;   // under: 0, 1, NONE: not looked yet
	bool arriving = false, atStart = false, dead = false;
	float regen = 0, podGround = 0;
	bool AcceptsOrder(int32_t frame, float hidden, bool player) const {
		return !arriving || !player || static_cast<float>(frame - born) >= hidden;
	}
	void SetArrival(int32_t frame, bool prebuilt) {
		born = frame;
		atStart = frame == 0;   // starting stores also apply to prebuilt armies
		arriving = atStart && !prebuilt;
	}
	template<class A> void Walk(A& a) { a(born, team, pod, under, arriving, atStart, dead, regen, podGround); }
};
struct Shell {
	int32_t team = 0, target = NONE;
	bool ground = false, paid = false;
	template<class A> void Walk(A& a) { a(team, target, ground, paid); }
};
struct Direct {                        // a short move driven by its goal
	float x = 0, y = 0, z = 0;
	int32_t since = 0;
	template<class A> void Walk(A& a) { a(x, y, z, since); }
};
struct State {
	Values values;
	std::map<int32_t, Def> defs;
	std::map<int32_t, Unit> units;
	std::map<int32_t, Shell> shells;       // by projectile
	std::map<int32_t, int32_t> inFlight;   // by team
	std::map<int32_t, int32_t> lastShot;   // by unit
	std::map<int32_t, int32_t> automatic;  // by unit: 1
	std::map<int32_t, Direct> direct;
	template<class A> void Walk(A& a) { a(values, defs, units, shells, inFlight, lastShot, automatic, direct); }
	const Def* DefOf(int32_t def) const;
	bool IsCommand(int32_t def) const;
	bool Begin(int32_t projectile, int32_t team, int32_t target);
	int32_t Release(int32_t projectile);   // prior share count, or 0 if already resolved or unknown
	void ForgetTarget(int32_t unit);
};

struct Wanted {                            // F36: one unit near the impact
	float hp = 0, personal = 0;
	bool sheltered = false;
};
bool LargestWanted(const std::vector<Wanted>& list, float& best);   // false: none counts
struct Hit {
	float wanted = 0, damage = 0, cost = 0;
};
// R5, R6: the shot's damage and cost from the stored energy, shared between split shells
Hit HitOf(const Shot& v, float energy, float split, float wanted);
// 13-092: the damage wanted at a unit under its own raised bubble of `bubble` (none: 0) - enough to break it, a structure's
// the minimum; with no bubble the wanted damage stands
float BubbleWanted(const Shot& v, float bubble, bool structure, float wanted);
float Wrap(float headingDifference);
// 13-044 (PARITY: the original pauses the special shot): paused while the cooldown since `lastShot` runs or the store is
// below the minimum; the order panel greys the Special button while it holds. lastShot NONE: never fired.
bool ShotPaused(const Shot& v, int32_t now, int32_t lastShot, float energy);
// 13-044: the button is for manual use. Automatic mode has an additional wait.
struct ShotStatus { bool manualPaused = false, autoPaused = false; };
ShotStatus ReadShotStatus(const Shot& v, int32_t now, int32_t lastShot, float energy, bool inactive, bool reloading);

} // namespace KT1::Core::Commander

#endif
