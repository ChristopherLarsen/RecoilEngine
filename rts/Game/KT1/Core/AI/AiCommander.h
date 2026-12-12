/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// PARITY-VALUES
// KT1 AI core: the AI command unit's own behaviour (port 14-050): defend the base with its special shot, run when hurt and
// outnumbered, walk back home when it strayed. No engine include; the brain feeds it what it sees and gives the order.
//
// Behaviour in our words (the original's AI commander loop, read for reference): after the opening minute, enemy land
// units within its weapon reach plus a margin of home pull it into a fight. It picks the most dangerous target first
// (giants, then higher tiers, artillery before direct fire), fires the special shot when the team has the energy and
// otherwise walks at the target and back. Away from the base core it refuses a fight the enemy's surface strength wins.
// Below a health share it stops fighting away from home. Badly hurt and swarmed it runs to the nearest defence. Farther
// than a set distance from home with nothing to do it walks home.

#ifndef KT1_CORE_AI_COMMANDER_H
#define KT1_CORE_AI_COMMANDER_H

#include <vector>

namespace KT1::Core::AI::Commander {

struct Values {
	float openSeconds = 60;          // PARITY:14-050 no fight before this game time (s)
	float reachMargin = 10;          // PARITY:14-050 added to the special shot's range (elmos) for the defence circle
	float coreRadius = 45;           // PARITY:14-050 inside this distance of home (elmos) it fights without weighing strength
	float strengthShare = 1.5f;      // PARITY:14-050 its own strength counts divided by this when weighing a fight
	float stopFightHealth = 0.75f;   // PARITY:14-050 below this health share it ends a fight away from home
	float stopFightAway = 30;        // PARITY:14-050 "away from home" for that rule (elmos)
	float runHealth = 0.7f;          // PARITY:14-050 below this health share it may run
	float runScan = 25;              // PARITY:14-050 radius it counts enemies in when deciding to run (elmos)
	int runCount = 3;                // PARITY:14-050 more than this many enemy air or land units nearby: run
	float homeRadius = 40;           // PARITY:14-050 farther than this from home (elmos; the original's 1600 squared) it walks back
	float minRunStep = 10;           // PARITY:14-050 a run spot nearer than this (elmos) is not worth a move
};

// target classes, most wanted first (the order of the original's priority list)
enum class Prey : int { Giant = 0, T3Artillery, T3Mobile, T2Artillery, T2Mobile, T1Artillery, T1Mobile, Other, None };
Prey PreyOf(bool giant, int tier, bool mobile, bool artillery);

struct Seen {                       // one enemy near its home
	int unit = -1;
	float x = 0, z = 0;
	Prey prey = Prey::Other;
	bool land = true;                 // a land or sea-surface unit (air and submerged units it cannot reach)
	bool scout = false;
	bool giant = false;
};

struct Input {
	float time = 0;                   // game seconds
	float x = 0, z = 0;               // where it is
	float homeX = 0, homeZ = 0;
	float health = 1;                 // share of max
	float shotRange = 0;              // its special shot's range (elmos)
	float energy = 0;                 // the team's stored energy
	float shotEnergy = 0;             // the special shot's energy
	bool upgrading = false;
	bool fighting = false;            // it was fighting last decision
	float enemyStrength = 0;          // enemy surface strength at the chosen target (less their command units)
	float ownStrength = 0;            // our surface strength there, and its own
	float selfStrength = 0;
	int airNear = 0, landNear = 0;    // enemies within runScan
	bool giantNear = false;
	bool hasRunSpot = false;          // a defence to run to
	float runX = 0, runZ = 0;
	std::vector<Seen> enemies;
};

enum class Act { None, Shoot, Charge, Retreat, Return, StopFight };
struct Decision { Act act = Act::None; int target = -1; float x = 0, z = 0; };

Decision Decide(const Input& in, const Values& v = {});
int PickTarget(const Input& in, const Values& v, float defenceRadius);   // -1: none

} // namespace KT1::Core::AI::Commander

#endif
